#include "backend_bytetech_he.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <hidapi/hidapi.h>
#include <set>

namespace g70 {

namespace {

constexpr int kReportLen = 64;
constexpr int kMaxDataLen = 56;
constexpr std::array<int, 7> kPollingRates = {125, 250, 500, 1000, 2000, 4000, 8000};

inline void pushU16Be(std::vector<uint8_t> &out, uint16_t v) {
    out.push_back(uint8_t((v >> 8) & 0xFF));
    out.push_back(uint8_t(v & 0xFF));
}

inline uint16_t readU16Be(const std::vector<uint8_t> &d, size_t off) {
    return uint16_t((uint16_t(d[off]) << 8) | uint16_t(d[off + 1]));
}

uint8_t computeChecksum(const uint8_t *report64) {
    uint32_t sum = 0;
    for (int i = 0; i < 63; ++i) sum += report64[i];
    return uint8_t((0xFFu - (sum & 0xFFu)) & 0xFFu);
}

int effective0x82Len(uint8_t zone) {
    switch (zone) {
    case 0x01: return 6;
    case 0x02: return 2;
    case 0x03: return 26;
    case 0x04: return 56;
    case 0x06: return 1;
    case 0x08: return 1;
    case 0x09: return 18;
    default: return 0;
    }
}

}  // namespace

ByteTechHeBackend::ByteTechHeBackend() {
    effects_ = {
        {0,  "Off",              true,  false, false, false, false, PreviewKind::Off},
        {1,  "Static",           false, false, false, false, false, PreviewKind::Solid},
        {2,  "Breathing",        false, false, true,  false, false, PreviewKind::Breathing},
        {3,  "Rainbow",          false, true,  true,  false, false, PreviewKind::RainbowWave},
        {4,  "Reactive",         false, false, true,  false, true,  PreviewKind::ReactiveKey},
        {5,  "Starry",           false, false, true,  false, false, PreviewKind::Twinkle},
        {6,  "Ripple",           false, false, true,  false, false, PreviewKind::RippleOut},
        {7,  "Key Ripples",      false, false, true,  false, true,  PreviewKind::ReactiveRipple},
        {8,  "Raindrops",        false, false, true,  false, false, PreviewKind::Rain},
        {9,  "Snowflakes",       false, false, true,  false, true,  PreviewKind::Twinkle},
        {10, "Continuous Flow",  false, false, true,  false, false, PreviewKind::ScrollingWave},
        {11, "Windmill",         false, false, true,  false, false, PreviewKind::Pinwheel},
        {12, "Follow Shadow",    false, false, true,  false, true,  PreviewKind::ReactiveFadeOff},
        {13, "Light Wave",       false, false, true,  false, false, PreviewKind::DiagonalWave},
        {14, "Scan",             false, false, true,  false, false, PreviewKind::Scanner},
        {15, "Rotating Circle",  false, true,  true,  false, false, PreviewKind::Pinwheel},
        {16, "Waterfall",        false, true,  true,  false, false, PreviewKind::Rain},
        {17, "Bloom",            false, false, true,  false, false, PreviewKind::CenterPulse},
        {18, "Spinning Storm",   false, false, true,  false, false, PreviewKind::Pinwheel},
    };
    reloadPresets();
}

void ByteTechHeBackend::setCustomPresetsDir(const QString &dir) {
    customPresetsDir_ = dir;
    reloadPresets();
}

void ByteTechHeBackend::reloadPresets() {
    presets_ = PresetLoader::loadForBackend("bytetech_he", customPresetsDir_);
    if (!connected_ && !presets_.empty() && activePreset_.id.empty()) {
        activePreset_ = presets_.front();
    }
}

bool ByteTechHeBackend::activatePresetById(const std::string &deviceId) {
    reloadPresets();
    for (const auto &p : presets_) {
        if (p.id == deviceId) {
            activePreset_ = p;
            return true;
        }
    }
    BoardPreset loaded;
    if (PresetLoader::loadById(deviceId, loaded, customPresetsDir_) && loaded.backend == "bytetech_he") {
        activePreset_ = std::move(loaded);
        return true;
    }
    return false;
}

DeviceInfo ByteTechHeBackend::info() const {
    DeviceInfo d;
    d.id = activePreset_.id;
    d.name = activePreset_.name.empty() ? "ByteTech HE Keyboard" : activePreset_.name;
    d.vid = activePreset_.vid;
    d.pid = activePreset_.pid;
    d.backend = "bytetech_he";
    d.transport = connected_ ? "wired" : "none";
    d.battery = -1;
    d.caps = activePreset_.caps;
    d.caps.maxBrightness = 5;
    d.caps.maxSpeed = 5;
    return d;
}

std::vector<uint8_t> ByteTechHeBackend::buildReport(uint8_t command, uint8_t zone, uint8_t reserved,
                                                    const std::vector<uint8_t> &data) const {
    if (data.size() > size_t(kMaxDataLen)) {
        throw DeviceError("ByteTech HE report payload exceeds 56 bytes");
    }
    const uint8_t reportId = activePreset_.hid.reportId ? activePreset_.hid.reportId : 0x09;
    std::vector<uint8_t> r(kReportLen, 0);
    r[0] = reportId;
    r[1] = command;
    r[2] = zone;
    r[3] = reserved;
    r[4] = 1;  // total
    r[5] = 0;  // sequence
    r[6] = uint8_t(data.size());
    if (!data.empty()) std::memcpy(r.data() + 7, data.data(), data.size());
    r[63] = computeChecksum(r.data());
    return r;
}

ByteTechHeBackend::DecodedReport ByteTechHeBackend::sendAndReceive(const std::vector<uint8_t> &report,
                                                                   uint8_t expectedCmd,
                                                                   int timeoutMs) {
    if (path_.empty()) throw DeviceError("ByteTech HE keyboard not connected");
    hid_device *h = hid_open_path(path_.c_str());
    if (!h) throw DeviceError("Cannot open ByteTech HE HID device (check udev permissions for 372e)");

    const int wr = hid_write(h, report.data(), report.size());
    if (wr < 0) {
        hid_close(h);
        throw DeviceError("ByteTech HE hid_write failed");
    }

    const uint8_t wantReportId = activePreset_.hid.reportId ? activePreset_.hid.reportId : 0x09;
    std::array<uint8_t, kReportLen> buf{};

    // Read up to 6 packets in case stale/interleaved reports are queued.
    for (int attempt = 0; attempt < 6; ++attempt) {
        buf.fill(0);
        const int rd = hid_read_timeout(h, buf.data(), buf.size(), timeoutMs);
        if (rd <= 0) break;

        std::array<uint8_t, kReportLen> full{};
        if (rd == 63) {
            full[0] = wantReportId;
            std::memcpy(full.data() + 1, buf.data(), 63);
        } else if (rd >= kReportLen) {
            std::memcpy(full.data(), buf.data(), kReportLen);
        } else {
            continue;
        }

        if (full[0] != wantReportId) continue;
        if (expectedCmd != 0 && full[1] != expectedCmd) continue;

        DecodedReport dec;
        dec.command = full[1];
        dec.zone = full[2];
        dec.reserved = full[3];
        dec.total = full[4];
        dec.sequence = full[5];
        dec.dataLength = full[6];
        int effLen = dec.dataLength;
        if (dec.command == 0x82 && effLen == 0) effLen = effective0x82Len(dec.zone);
        effLen = std::min(effLen, kMaxDataLen);
        dec.data.assign(full.begin() + 7, full.begin() + 7 + effLen);
        dec.checksumValid = (full[63] == computeChecksum(full.data()));
        hid_close(h);
        return dec;
    }

    hid_close(h);
    throw DeviceError("ByteTech HE device did not reply");
}

void ByteTechHeBackend::probePrecision() {
    distanceUnitMm_ = activePreset_.caps.travelStepMm > 0.0 ? activePreset_.caps.travelStepMm : 0.01;
    try {
        const auto rep = sendAndReceive(buildReport(0x82, 0x08, 0, {}), 0x82, 250);
        if (!rep.data.empty()) {
            const uint8_t mult = rep.data[0];
            if (mult == 5) distanceUnitMm_ = 0.005;
            else if (mult == 10) distanceUnitMm_ = 0.01;
            else if (mult == 1) distanceUnitMm_ = 0.001;
        }
    } catch (...) {
        // Keep preset default precision
    }
}

uint16_t ByteTechHeBackend::mmToUnits(double mm) const {
    const double unit = distanceUnitMm_ > 0.0 ? distanceUnitMm_ : 0.01;
    const long v = std::lround((mm * 1000.0) / (unit * 1000.0));
    return uint16_t(std::clamp<long>(v, 0, 0xFFFF));
}

double ByteTechHeBackend::unitsToMm(uint16_t units) const {
    const double unit = distanceUnitMm_ > 0.0 ? distanceUnitMm_ : 0.01;
    return double(units) * unit;
}

int ByteTechHeBackend::indexOfHwPos(int hwPos) const {
    for (size_t i = 0; i < activePreset_.layout.size(); ++i) {
        if (activePreset_.layout[i].hwPos == hwPos) return int(i);
    }
    return -1;
}

bool ByteTechHeBackend::probe() {
    if (presets_.empty()) reloadPresets();
    if (presets_.empty()) {
        connected_ = false;
        path_.clear();
        return false;
    }

    hid::init();
    hid_device_info *head = hid_enumerate(0, 0);
    std::string foundPath;
    const BoardPreset *matched = nullptr;

    for (hid_device_info *p = head; p && !matched; p = p->next) {
        if (!p->path) continue;
        for (const auto &preset : presets_) {
            if (p->vendor_id != preset.vid || p->product_id != preset.pid) continue;
            const uint16_t wantPage = preset.hid.usagePage ? preset.hid.usagePage : 0xFF60;
            const uint16_t wantUsage = preset.hid.usage ? preset.hid.usage : 0x0061;
            if (p->usage_page == wantPage && p->usage == wantUsage) {
                foundPath = p->path;
                matched = &preset;
                break;
            }
        }
    }
    if (head) hid_free_enumeration(head);

    if (!matched) {
        connected_ = false;
        path_.clear();
        liveTravelActive_ = false;
        return false;
    }

    const bool newlyConnected = (!connected_ || path_ != foundPath || activePreset_.id != matched->id);
    path_ = foundPath;
    activePreset_ = *matched;
    connected_ = true;

    if (newlyConnected) {
        probePrecision();
    }
    return true;
}

void ByteTechHeBackend::applyEffect(int effectId, Rgb color, int brightness, int speed,
                                    int /*direction*/, bool colorful) {
    const uint8_t mode = uint8_t(std::clamp(effectId, 0, 18));
    const uint8_t mix = colorful ? 7 : 0;
    const uint8_t bri = uint8_t(std::clamp(brightness, 0, 5) * 4);  // 0..20
    const uint8_t spd = uint8_t(std::clamp(speed - 1, 0, 4));       // 0..4
    const std::vector<uint8_t> data = {mode, mix, color.r, color.g, color.b, bri, spd};
    sendAndReceive(buildReport(0x04, 1, 0, data), 0x04);
}

std::vector<KeyActuation> ByteTechHeBackend::readActuationAll() {
    const auto &L = activePreset_.layout;
    std::vector<KeyActuation> out(L.size());
    if (L.empty()) return out;

    // 1. Read Actuation Points in chunks of 11 keys (11 * 5 = 55 <= 56 bytes reply)
    for (size_t off = 0; off < L.size(); off += 11) {
        std::vector<uint8_t> req;
        for (size_t i = off; i < std::min(L.size(), off + 11); ++i) {
            pushU16Be(req, uint16_t(L[i].hwPos));
        }
        const auto rep = sendAndReceive(buildReport(0x93, 0, 0, req), 0x93);
        for (size_t pos = 0; pos + 5 <= rep.data.size(); pos += 5) {
            const int idx = indexOfHwPos(readU16Be(rep.data, pos));
            if (idx >= 0) {
                out[size_t(idx)].actuationMm = unitsToMm(readU16Be(rep.data, pos + 2));
            }
        }
    }

    // 2. Read Rapid Trigger in chunks of 6 keys (6 * 8 = 48 <= 56 bytes reply)
    for (size_t off = 0; off < L.size(); off += 6) {
        std::vector<uint8_t> req;
        for (size_t i = off; i < std::min(L.size(), off + 6); ++i) {
            pushU16Be(req, uint16_t(L[i].hwPos));
        }
        const auto rep = sendAndReceive(buildReport(0x99, 0, 0, req), 0x99);
        for (size_t pos = 0; pos + 8 <= rep.data.size(); pos += 8) {
            const int idx = indexOfHwPos(readU16Be(rep.data, pos));
            if (idx >= 0) {
                out[size_t(idx)].rapidTrigger = (rep.data[pos + 2] != 0);
                out[size_t(idx)].rtReleaseMm = unitsToMm(readU16Be(rep.data, pos + 3));
                out[size_t(idx)].rtPressMm = unitsToMm(readU16Be(rep.data, pos + 5));
            }
        }
    }

    // 3. Read Deadzone in chunks of 6 keys (6 * 8 = 48 <= 56 bytes reply)
    for (size_t off = 0; off < L.size(); off += 6) {
        std::vector<uint8_t> req;
        for (size_t i = off; i < std::min(L.size(), off + 6); ++i) {
            pushU16Be(req, uint16_t(L[i].hwPos));
        }
        const auto rep = sendAndReceive(buildReport(0x96, 0, 0, req), 0x96);
        for (size_t pos = 0; pos + 8 <= rep.data.size(); pos += 8) {
            const int idx = indexOfHwPos(readU16Be(rep.data, pos));
            if (idx >= 0) {
                out[size_t(idx)].deadzoneTopMm = unitsToMm(readU16Be(rep.data, pos + 2));
                out[size_t(idx)].deadzoneBottomMm = unitsToMm(readU16Be(rep.data, pos + 4));
                out[size_t(idx)].deadzoneEnabled = (rep.data[pos + 7] != 0);
            }
        }
    }

    return out;
}

void ByteTechHeBackend::applyActuation(const std::vector<int> &keyIndices, const KeyActuation &cfg) {
    const auto &L = activePreset_.layout;
    std::vector<int> targets = keyIndices;
    if (targets.empty()) {
        targets.reserve(L.size());
        for (size_t i = 0; i < L.size(); ++i) targets.push_back(int(i));
    }
    const bool isGlobal = (targets.size() == L.size());

    // 1. Actuation Point (CMD 0x13, 11 x 5-byte records per report)
    const uint16_t apUnits = mmToUnits(std::clamp(cfg.actuationMm,
                                                  activePreset_.caps.minTravelMm,
                                                  activePreset_.caps.maxTravelMm));
    for (size_t off = 0; off < targets.size(); off += 11) {
        std::vector<uint8_t> data;
        for (size_t i = off; i < std::min(targets.size(), off + 11); ++i) {
            const int idx = targets[i];
            if (idx < 0 || size_t(idx) >= L.size()) continue;
            pushU16Be(data, uint16_t(L[size_t(idx)].hwPos));
            pushU16Be(data, apUnits);
            data.push_back(uint8_t(isGlobal ? 1 : 0));
        }
        if (!data.empty()) sendAndReceive(buildReport(0x13, 0, 0, data), 0x13);
    }

    // 2. Rapid Trigger (CMD 0x19, 6 x 8-byte records per report)
    const uint16_t relUnits = mmToUnits(std::max(0.01, cfg.rtReleaseMm));
    const uint16_t prsUnits = mmToUnits(std::max(0.01, cfg.rtPressMm));
    for (size_t off = 0; off < targets.size(); off += 6) {
        std::vector<uint8_t> data;
        for (size_t i = off; i < std::min(targets.size(), off + 6); ++i) {
            const int idx = targets[i];
            if (idx < 0 || size_t(idx) >= L.size()) continue;
            pushU16Be(data, uint16_t(L[size_t(idx)].hwPos));
            data.push_back(uint8_t(cfg.rapidTrigger ? 1 : 0));
            pushU16Be(data, relUnits);
            pushU16Be(data, prsUnits);
            data.push_back(uint8_t(isGlobal ? 1 : 0));
        }
        if (!data.empty()) sendAndReceive(buildReport(0x19, 0, 0, data), 0x19);
    }

    // 3. Deadzone (CMD 0x16, 6 x 8-byte records per report)
    const uint16_t topUnits = mmToUnits(std::max(0.0, cfg.deadzoneTopMm));
    const uint16_t botUnits = mmToUnits(std::max(0.0, cfg.deadzoneBottomMm));
    for (size_t off = 0; off < targets.size(); off += 6) {
        std::vector<uint8_t> data;
        for (size_t i = off; i < std::min(targets.size(), off + 6); ++i) {
            const int idx = targets[i];
            if (idx < 0 || size_t(idx) >= L.size()) continue;
            pushU16Be(data, uint16_t(L[size_t(idx)].hwPos));
            pushU16Be(data, topUnits);
            pushU16Be(data, botUnits);
            data.push_back(uint8_t(isGlobal ? 1 : 0));
            data.push_back(uint8_t(cfg.deadzoneEnabled ? 1 : 0));
        }
        if (!data.empty()) sendAndReceive(buildReport(0x16, 0, 0, data), 0x16);
    }
}

std::vector<double> ByteTechHeBackend::pollLiveTravel() {
    const auto &L = activePreset_.layout;
    std::vector<double> depths(L.size(), 0.0);
    if (L.empty()) return depths;

    if (!liveTravelActive_) {
        sendAndReceive(buildReport(0x98, 0, 0, {}), 0x98, 250);
        liveTravelActive_ = true;
    }

    // 9 keys * 6 bytes = 54 <= 56 bytes reply
    for (size_t off = 0; off < L.size(); off += 9) {
        std::vector<uint8_t> req;
        for (size_t i = off; i < std::min(L.size(), off + 9); ++i) {
            pushU16Be(req, uint16_t(L[i].hwPos));
        }
        const auto rep = sendAndReceive(buildReport(0x98, 1, 0, req), 0x98, 150);
        for (size_t pos = 0; pos + 6 <= rep.data.size(); pos += 6) {
            const int idx = indexOfHwPos(readU16Be(rep.data, pos));
            if (idx >= 0) {
                depths[size_t(idx)] = unitsToMm(readU16Be(rep.data, pos + 2));
            }
        }
    }
    return depths;
}

void ByteTechHeBackend::stopLiveTravel() {
    if (!liveTravelActive_) return;
    liveTravelActive_ = false;
    try {
        sendAndReceive(buildReport(0x98, 2, 0, {}), 0x98, 200);
    } catch (...) {
    }
}

std::vector<SocdPair> ByteTechHeBackend::readSocdPairs() {
    std::vector<SocdPair> pairs;
    const auto listRep = sendAndReceive(buildReport(0x92, 0, 0, {}), 0x92);
    std::set<std::pair<int, int>> seen;
    for (size_t off = 0; off + 2 <= listRep.data.size(); off += 2) {
        const uint16_t pos = readU16Be(listRep.data, off);
        if (pos == 0) continue;
        std::vector<uint8_t> req;
        pushU16Be(req, pos);
        const auto rep = sendAndReceive(buildReport(0x92, 0, 0, req), 0x92);
        if (rep.reserved == 4 && rep.data.size() >= 6 && rep.data[0] == 2) {
            const int idxA = indexOfHwPos(readU16Be(rep.data, 1));
            const int idxB = indexOfHwPos(readU16Be(rep.data, 3));
            const int mode = int(rep.data[5]);
            if (idxA >= 0 && idxB >= 0) {
                const auto canon = std::make_pair(std::min(idxA, idxB), std::max(idxA, idxB));
                if (!seen.count(canon)) {
                    seen.insert(canon);
                    pairs.push_back({idxA, idxB, mode});
                }
            }
        }
    }
    return pairs;
}

void ByteTechHeBackend::setSocdPair(int keyA, int keyB, int mode) {
    const auto &L = activePreset_.layout;
    if (keyA < 0 || size_t(keyA) >= L.size() || keyB < 0 || size_t(keyB) >= L.size() || keyA == keyB) {
        throw DeviceError("Invalid SOCD key pair");
    }
    std::vector<uint8_t> data;
    data.push_back(2);
    pushU16Be(data, uint16_t(L[size_t(keyA)].hwPos));
    pushU16Be(data, uint16_t(L[size_t(keyB)].hwPos));
    data.push_back(uint8_t(std::clamp(mode, 0, 3)));
    sendAndReceive(buildReport(0x12, 0, 4, data), 0x12);
}

void ByteTechHeBackend::removeSocdKey(int keyIndex) {
    const auto &L = activePreset_.layout;
    if (keyIndex < 0 || size_t(keyIndex) >= L.size()) return;
    std::vector<uint8_t> data;
    pushU16Be(data, uint16_t(L[size_t(keyIndex)].hwPos));
    data.push_back(0);
    sendAndReceive(buildReport(0x12, 0, 0, data), 0x12);
}

int ByteTechHeBackend::readPollingRate() {
    const auto rep = sendAndReceive(buildReport(0x84, 0x17, 0, {0}), 0x84);
    if (!rep.data.empty() && rep.data[0] < kPollingRates.size()) {
        return kPollingRates[rep.data[0]];
    }
    return 1000;
}

void ByteTechHeBackend::setPollingRate(int hz) {
    int level = -1;
    for (size_t i = 0; i < kPollingRates.size(); ++i) {
        if (kPollingRates[i] == hz) {
            level = int(i);
            break;
        }
    }
    if (level < 0) throw DeviceError("Unsupported polling rate");
    sendAndReceive(buildReport(0x04, 0x17, 0, {uint8_t(level)}), 0x04);
}

int ByteTechHeBackend::readActiveProfile() {
    const auto rep = sendAndReceive(buildReport(0x90, 0, 0, {0}), 0x90);
    return rep.data.empty() ? 0 : int(rep.data[0]);
}

void ByteTechHeBackend::setActiveProfile(int slot) {
    const uint8_t s = uint8_t(std::clamp(slot, 0, 3));
    sendAndReceive(buildReport(0x10, 0, 0, {s}), 0x10);
}

bool ByteTechHeBackend::readWinLock() {
    const auto rep = sendAndReceive(buildReport(0x84, 21, 0, {}), 0x84);
    return !rep.data.empty() && rep.data[0] != 0;
}

void ByteTechHeBackend::setWinLock(bool locked) {
    sendAndReceive(buildReport(0x04, 21, 0, {uint8_t(locked ? 1 : 0)}), 0x04);
}

bool ByteTechHeBackend::readMacMode() {
    const auto rep = sendAndReceive(buildReport(0x84, 17, 0, {}), 0x84);
    return !rep.data.empty() && rep.data[0] != 0;
}

void ByteTechHeBackend::setMacMode(bool isMac) {
    sendAndReceive(buildReport(0x04, 17, 0, {uint8_t(isMac ? 1 : 0)}), 0x04);
}

}  // namespace g70
