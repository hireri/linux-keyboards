#include "backend_via.h"
#include "hid_lock.h"
#include "definition_fetcher.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <hidapi/hidapi.h>

namespace g70 {

namespace {

constexpr uint16_t kViaUsagePage = 0xFF60;
constexpr uint16_t kViaUsage = 0x0061;
constexpr int kViaReportSize = 32;
constexpr int kMaxKeymapChunkBytes = 28;
constexpr int kKeymapBufferHeaderBytes = 4;
constexpr int kMaxViaLayers = 16;

// Standard VIA protocol command IDs
constexpr uint8_t kIdGetProtocolVersion = 0x01;
constexpr uint8_t kIdDynamicKeymapGetKeycode = 0x04;
constexpr uint8_t kIdDynamicKeymapSetKeycode = 0x05;
constexpr uint8_t kIdCustomSetValue = 0x07;
constexpr uint8_t kIdCustomGetValue = 0x08;
constexpr uint8_t kIdCustomSave = 0x09;
constexpr uint8_t kIdDynamicKeymapGetLayerCount = 0x11;
constexpr uint8_t kIdDynamicKeymapGetBuffer = 0x12;

// QMK RGB Matrix channel (VIA v3)
constexpr uint8_t kChannelRgbMatrix = 0x03;
constexpr uint8_t kRgbMatrixBrightness = 0x01;
constexpr uint8_t kRgbMatrixEffect = 0x02;
constexpr uint8_t kRgbMatrixEffectSpeed = 0x03;
constexpr uint8_t kRgbMatrixColor = 0x04;

void rgbToQmkHs(Rgb c, uint8_t &outH, uint8_t &outS) {
    const double r = c.r / 255.0, g = c.g / 255.0, b = c.b / 255.0;
    const double mx = std::max({r, g, b}), mn = std::min({r, g, b});
    const double d = mx - mn;
    double h = 0.0;
    if (d > 1e-6) {
        if (mx == r) h = std::fmod((g - b) / d + 6.0, 6.0) / 6.0;
        else if (mx == g) h = ((b - r) / d + 2.0) / 6.0;
        else h = ((r - g) / d + 4.0) / 6.0;
    }
    const double s = mx > 1e-6 ? d / mx : 0.0;
    outH = uint8_t(std::clamp(int(std::round(h * 255.0)), 0, 255));
    outS = uint8_t(std::clamp(int(std::round(s * 255.0)), 0, 255));
}

// Format A: pre-parsed usevia.app v3/v2 compiled definitions (layouts.keys[]).
bool parseCompiledLayoutKeys(const QJsonArray &keys, std::vector<KeySpec> &layout) {
    layout.clear();
    int slot = 1;
    for (const QJsonValue &kv : keys) {
        const QJsonObject o = kv.toObject();
        if (o.value(QStringLiteral("d")).toBool(false)) continue;  // decal
        const int r = o.value(QStringLiteral("row")).toInt(0);
        const int c = o.value(QStringLiteral("col")).toInt(0);
        KeySpec ks;
        ks.label = std::to_string(r) + "," + std::to_string(c);
        ks.slot = slot++;
        ks.row = r;
        ks.col = c;
        ks.x = o.value(QStringLiteral("x")).toDouble(0.0);
        ks.y = o.value(QStringLiteral("y")).toDouble(0.0);
        ks.w = o.value(QStringLiteral("w")).toDouble(1.0);
        ks.h = o.value(QStringLiteral("h")).toDouble(1.0);
        layout.push_back(std::move(ks));
    }
    return !layout.empty();
}

// Format B: raw VIA KLE keymap array (layouts.keymap[][]).
void parseRawKeymapRows(const QJsonArray &keymap, std::vector<KeySpec> &layout) {
    layout.clear();
    double curY = 0.0;
    int slot = 1;
    for (const QJsonValue &rowVal : keymap) {
        if (!rowVal.isArray()) continue;
        double curX = 0.0;
        double nextW = 1.0, nextH = 1.0;
        for (const QJsonValue &item : rowVal.toArray()) {
            if (item.isObject()) {
                const QJsonObject obj = item.toObject();
                curX += obj.value(QStringLiteral("x")).toDouble(0.0);
                curY += obj.value(QStringLiteral("y")).toDouble(0.0);
                nextW = obj.value(QStringLiteral("w")).toDouble(1.0);
                nextH = obj.value(QStringLiteral("h")).toDouble(1.0);
            } else if (item.isString()) {
                const QString s = item.toString();
                const QString topLeft = s.section(QLatin1Char('\n'), 0, 0);
                const QStringList rc = topLeft.split(QLatin1Char(','));
                int r = 0, c = 0;
                if (rc.size() == 2) {
                    r = rc[0].toInt();
                    c = rc[1].toInt();
                }
                KeySpec ks;
                ks.label = topLeft.toStdString();
                ks.slot = slot++;
                ks.row = r;
                ks.col = c;
                ks.x = curX;
                ks.y = curY;
                ks.w = nextW;
                ks.h = nextH;
                layout.push_back(std::move(ks));
                curX += nextW;
                nextW = 1.0;
                nextH = 1.0;
            }
        }
        curY += 1.0;
    }
}

}  // namespace

ViaBackend::ViaBackend() {
    // Common QMK RGB Matrix effect IDs (only Off and Solid are simulated on screen;
    // firmware-specific animations use PreviewKind::None so we never show a wrong preview).
    effects_ = {
        {0,  "Off",                 true,  false, false, false, false, PreviewKind::Off},
        {1,  "Solid colour",        false, false, false, false, false, PreviewKind::Solid},
        {2,  "Alphas mods",         false, false, false, false, false, PreviewKind::None},
        {3,  "Gradient up/down",    false, false, false, false, false, PreviewKind::None},
        {4,  "Gradient left/right", false, false, false, false, false, PreviewKind::None},
        {5,  "Breathing",           false, false, true,  false, false, PreviewKind::None},
        {6,  "Cycle all",           false, true,  true,  false, false, PreviewKind::None},
        {7,  "Cycle left/right",    false, true,  true,  true,  false, PreviewKind::None},
        {8,  "Cycle up/down",       false, true,  true,  true,  false, PreviewKind::None},
        {9,  "Cycle out/in",        false, true,  true,  false, false, PreviewKind::None},
        {10, "Cycle pinwheel",      false, true,  true,  false, false, PreviewKind::None},
        {11, "Raindrops",           false, true,  true,  false, false, PreviewKind::None},
        {12, "Solid reactive",      false, false, true,  false, true,  PreviewKind::None},
        {13, "Splash",              false, true,  true,  false, true,  PreviewKind::None},
    };
}

DeviceInfo ViaBackend::info() const {
    DeviceInfo d;
    d.id = id_;
    d.name = name_;
    d.vid = vid_;
    d.pid = pid_;
    d.backend = "via";
    d.transport = connected_ ? "wired" : "none";
    d.battery = -1;
    d.caps.hasPerKeyRgb = false;
    d.caps.hasEffects = hasRgbMatrix_;
    d.caps.hasKeymap = connected_;
    d.caps.hasReadBack = false;
    d.caps.hasBattery = false;
    d.caps.maxBrightness = 5;
    d.caps.maxSpeed = 5;
    return d;
}

std::vector<uint8_t> ViaBackend::sendCommand(const std::vector<uint8_t> &payload) {
    if (path_.empty()) throw DeviceError("VIA keyboard not connected");
    HidBusLock busLock;
    hid_device *h = hid_open_path(path_.c_str());
    if (!h) throw DeviceError("Cannot open VIA HID device (check udev permissions)");

    std::vector<uint8_t> tx(kViaReportSize + 1, 0);
    const size_t n = std::min(payload.size(), size_t(kViaReportSize));
    std::memcpy(tx.data() + 1, payload.data(), n);

    const int wr = hid_write(h, tx.data(), tx.size());
    if (wr < 0) {
        hid_close(h);
        throw DeviceError("VIA hid_write failed");
    }

    std::vector<uint8_t> rx(kViaReportSize, 0);
    const int rd = hid_read_timeout(h, rx.data(), rx.size(), 500);
    hid_close(h);
    if (rd <= 0) throw DeviceError("VIA device did not reply");
    return rx;
}

bool ViaBackend::probe() {
    HidBusLock busLock;
    hid_init();
    hid_device_info *head = hid_enumerate(0, 0);
    std::string foundPath, foundName;
    uint16_t foundVid = 0, foundPid = 0;

    for (hid_device_info *p = head; p; p = p->next) {
        // Skip Galaxy 70 (05ac:024f) and ByteTech HE (372e:*) which also use FF60:0061
        if (p->vendor_id == 0x05ac && p->product_id == 0x024f) continue;
        if (p->vendor_id == 0x372e) continue;
        if (p->usage_page == kViaUsagePage && p->usage == kViaUsage && p->path) {
            foundPath = p->path;
            foundVid = p->vendor_id;
            foundPid = p->product_id;
            if (p->product_string) {
                for (const wchar_t *q = p->product_string; *q; ++q)
                    foundName += char(*q < 128 ? *q : '?');
            }
            break;
        }
    }
    if (head) hid_free_enumeration(head);

    if (foundPath.empty()) {
        connected_ = false;
        path_.clear();
        return false;
    }

    path_ = foundPath;
    vid_ = foundVid;
    pid_ = foundPid;
    char idBuf[16];
    std::snprintf(idBuf, sizeof idBuf, "%04x_%04x", vid_, pid_);
    id_ = idBuf;
    name_ = foundName.empty() ? ("VIA Keyboard (" + id_ + ")") : foundName;

    try {
        auto ver = sendCommand({kIdGetProtocolVersion});
        if (ver.size() < 3 || ver[0] != kIdGetProtocolVersion) {
            connected_ = false;
            return false;
        }
        protocolVersion_ = (int(ver[1]) << 8) | int(ver[2]);
        connected_ = (protocolVersion_ >= 9);
        if (!connected_) return false;

        // Query layer count
        try {
            auto lc = sendCommand({kIdDynamicKeymapGetLayerCount});
            if (lc.size() >= 2 && lc[0] == kIdDynamicKeymapGetLayerCount && lc[1] > 0 && lc[1] <= kMaxViaLayers)
                layers_ = lc[1];
        } catch (const std::exception &) {
            layers_ = 4;
        }

        // Probe whether QMK RGB Matrix channel responds
        hasRgbMatrix_ = false;
        try {
            auto br = sendCommand({kIdCustomGetValue, kChannelRgbMatrix, kRgbMatrixBrightness});
            if (br.size() >= 4 && br[0] == kIdCustomGetValue && br[1] == kChannelRgbMatrix)
                hasRgbMatrix_ = true;
        } catch (const std::exception &) {
        }

        if (!loadViaJson(id_)) {
            buildGenericGridLayout(matrixRows_, matrixCols_);
        }
        return true;
    } catch (const std::exception &) {
        connected_ = false;
        return false;
    }
}

bool ViaBackend::loadViaJson(const std::string &id) {
    QString jsonPath;
    const QString localPath = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                            + QStringLiteral("/linux-keyboards/keyboards/") + QString::fromStdString(id)
                            + QStringLiteral("/via.json");
    if (QFileInfo::exists(localPath)) {
        jsonPath = localPath;
    } else {
        // Download once from usevia.app (v3/v2) and cache in ~/.cache/linux-keyboards/via/
        jsonPath = DefinitionFetcher::fetchViaDefinition(vid_, pid_);
    }
    if (jsonPath.isEmpty()) return false;

    QFile f(jsonPath);
    if (!f.open(QIODevice::ReadOnly)) return false;

    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    if (root.contains(QStringLiteral("name")))
        name_ = root.value(QStringLiteral("name")).toString().toStdString();

    const QJsonObject matrix = root.value(QStringLiteral("matrix")).toObject();
    if (matrix.contains(QStringLiteral("rows"))) matrixRows_ = matrix.value(QStringLiteral("rows")).toInt(5);
    if (matrix.contains(QStringLiteral("cols"))) matrixCols_ = matrix.value(QStringLiteral("cols")).toInt(14);

    const QJsonObject layoutsObj = root.value(QStringLiteral("layouts")).toObject();

    const QJsonArray preKeys = layoutsObj.value(QStringLiteral("keys")).toArray();
    if (!preKeys.isEmpty()) {
        return parseCompiledLayoutKeys(preKeys, layout_);
    }

    const QJsonArray keymap = layoutsObj.value(QStringLiteral("keymap")).toArray();
    if (keymap.isEmpty()) return false;

    parseRawKeymapRows(keymap, layout_);
    return !layout_.empty();
}

void ViaBackend::buildGenericGridLayout(int rows, int cols) {
    layout_.clear();
    int slot = 1;
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            KeySpec ks;
            ks.label = std::to_string(r) + "," + std::to_string(c);
            ks.slot = slot++;
            ks.row = r;
            ks.col = c;
            ks.x = double(c);
            ks.y = double(r);
            ks.w = 1.0;
            ks.h = 1.0;
            layout_.push_back(std::move(ks));
        }
    }
}

void ViaBackend::applyEffect(int effectId, Rgb color, int brightness, int speed,
                             int /*direction*/, bool /*colorful*/) {
    if (!hasRgbMatrix_) throw DeviceError("QMK RGB Matrix not supported by this VIA keyboard");
    const uint8_t br = uint8_t(std::clamp(brightness, 0, 5) * 51);
    const uint8_t sp = uint8_t(std::clamp(speed, 0, 5) * 51);
    uint8_t h = 0, s = 0;
    rgbToQmkHs(color, h, s);

    sendCommand({kIdCustomSetValue, kChannelRgbMatrix, kRgbMatrixBrightness, br});
    sendCommand({kIdCustomSetValue, kChannelRgbMatrix, kRgbMatrixEffect, uint8_t(effectId)});
    sendCommand({kIdCustomSetValue, kChannelRgbMatrix, kRgbMatrixEffectSpeed, sp});
    sendCommand({kIdCustomSetValue, kChannelRgbMatrix, kRgbMatrixColor, h, s});
    sendCommand({kIdCustomSave, kChannelRgbMatrix});
}

std::vector<uint16_t> ViaBackend::readKeymapLayer(int layer) {
    std::vector<uint16_t> out(layout_.size(), 0);
    if (!connected_ || layout_.empty()) return out;

    // Bulk read using id_dynamic_keymap_get_buffer
    const int totalKeys = matrixRows_ * matrixCols_;
    const int layerBytes = totalKeys * 2;
    const int baseOffset = layer * layerBytes;
    std::vector<uint8_t> raw(size_t(layerBytes), 0);

    for (int off = 0; off < layerBytes; off += kMaxKeymapChunkBytes) {
        const uint8_t chunk = uint8_t(std::min(kMaxKeymapChunkBytes, layerBytes - off));
        const uint16_t addr = uint16_t(baseOffset + off);
        auto rx = sendCommand({
            kIdDynamicKeymapGetBuffer,
            uint8_t((addr >> 8) & 0xFF),
            uint8_t(addr & 0xFF),
            chunk
        });
        if (rx.size() >= size_t(kKeymapBufferHeaderBytes + chunk)) {
            std::memcpy(raw.data() + off, rx.data() + kKeymapBufferHeaderBytes, chunk);
        }
    }

    for (size_t i = 0; i < layout_.size(); ++i) {
        const int idx = layout_[i].row * matrixCols_ + layout_[i].col;
        if (idx >= 0 && idx < totalKeys) {
            out[i] = (uint16_t(raw[size_t(idx * 2)]) << 8) | uint16_t(raw[size_t(idx * 2 + 1)]);
        }
    }
    return out;
}

void ViaBackend::setKeycode(int layer, int row, int col, uint16_t keycode) {
    sendCommand({
        kIdDynamicKeymapSetKeycode,
        uint8_t(layer),
        uint8_t(row),
        uint8_t(col),
        uint8_t((keycode >> 8) & 0xFF),
        uint8_t(keycode & 0xFF)
    });
}

const std::vector<std::pair<uint16_t, std::string>> &ViaBackend::commonKeycodes() {
    static const std::vector<std::pair<uint16_t, std::string>> kCodes = {
        {0x0000, "None"}, {0x0001, "Trans"},
        {0x0004, "A"}, {0x0005, "B"}, {0x0006, "C"}, {0x0007, "D"}, {0x0008, "E"}, {0x0009, "F"},
        {0x000A, "G"}, {0x000B, "H"}, {0x000C, "I"}, {0x000D, "J"}, {0x000E, "K"}, {0x000F, "L"},
        {0x0010, "M"}, {0x0011, "N"}, {0x0012, "O"}, {0x0013, "P"}, {0x0014, "Q"}, {0x0015, "R"},
        {0x0016, "S"}, {0x0017, "T"}, {0x0018, "U"}, {0x0019, "V"}, {0x001A, "W"}, {0x001B, "X"},
        {0x001C, "Y"}, {0x001D, "Z"},
        {0x001E, "1"}, {0x001F, "2"}, {0x0020, "3"}, {0x0021, "4"}, {0x0022, "5"},
        {0x0023, "6"}, {0x0024, "7"}, {0x0025, "8"}, {0x0026, "9"}, {0x0027, "0"},
        {0x0028, "Enter"}, {0x0029, "Esc"}, {0x002A, "Bksp"}, {0x002B, "Tab"}, {0x002C, "Space"},
        {0x002D, "-"}, {0x002E, "="}, {0x002F, "["}, {0x0030, "]"}, {0x0031, "\\"},
        {0x0033, ";"}, {0x0034, "'"}, {0x0035, "`"}, {0x0036, ","}, {0x0037, "."}, {0x0038, "/"},
        {0x0039, "Caps"},
        {0x003A, "F1"}, {0x003B, "F2"}, {0x003C, "F3"}, {0x003D, "F4"}, {0x003E, "F5"}, {0x003F, "F6"},
        {0x0040, "F7"}, {0x0041, "F8"}, {0x0042, "F9"}, {0x0043, "F10"}, {0x0044, "F11"}, {0x0045, "F12"},
        {0x0046, "PrtSc"}, {0x0049, "Ins"}, {0x004A, "Home"}, {0x004B, "PgUp"},
        {0x004C, "Del"}, {0x004D, "End"}, {0x004E, "PgDn"},
        {0x004F, "Right"}, {0x0050, "Left"}, {0x0051, "Down"}, {0x0052, "Up"},
        {0x00E0, "LCtrl"}, {0x00E1, "LShift"}, {0x00E2, "LAlt"}, {0x00E3, "LSuper"},
        {0x00E4, "RCtrl"}, {0x00E5, "RShift"}, {0x00E6, "RAlt"}, {0x00E7, "RSuper"},
        {0x00A8, "Mute"}, {0x00A9, "Vol+"}, {0x00AA, "Vol-"}, {0x00AE, "Play"},
        {0x5220, "MO(0)"}, {0x5221, "MO(1)"}, {0x5222, "MO(2)"}, {0x5223, "MO(3)"},
    };
    return kCodes;
}

std::string ViaBackend::keycodeLabel(uint16_t kc) {
    for (const auto &kv : commonKeycodes()) {
        if (kv.first == kc) return kv.second;
    }
    if ((kc & 0xFF00) == 0x5200) {
        return "MO(" + std::to_string(kc & 0x1F) + ")";
    }
    char buf[12];
    std::snprintf(buf, sizeof buf, "0x%04X", kc);
    return buf;
}

}  // namespace g70
