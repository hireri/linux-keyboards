#include "backend_galaxy70.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

#include <map>

namespace g70 {

Galaxy70Backend::Galaxy70Backend() {
    for (const auto &k : g70::layout()) {
        layout_.push_back({k.label, k.slot, 0, 0, k.x, k.y, k.w, 1.0});
    }
    auto previewForGalaxy70 = [](int id) -> PreviewKind {
        switch (id) {
        case 0: return PreviewKind::Off;
        case 1: return PreviewKind::Solid;
        case 2: return PreviewKind::ReactiveKey;
        case 3: return PreviewKind::ReactiveFadeOff;
        case 4: return PreviewKind::Twinkle;
        case 5: return PreviewKind::Rain;
        case 6: return PreviewKind::RainbowWave;
        case 7: return PreviewKind::Breathing;
        case 8: return PreviewKind::SpectrumCycle;
        case 9: return PreviewKind::RippleOut;
        case 10: return PreviewKind::ScrollingWave;
        case 11: return PreviewKind::Marquee;
        case 12: return PreviewKind::Pinwheel;
        case 13: return PreviewKind::ReactiveRing;
        case 14: return PreviewKind::ReactiveRowBeam;
        case 15: return PreviewKind::ReactiveRipple;
        case 16: return PreviewKind::DiagonalWave;
        case 17: return PreviewKind::CenterPulse;
        case 18: return PreviewKind::DiagonalBand;
        case 19: return PreviewKind::Scanner;
        default: return PreviewKind::None;
        }
    };
    for (const auto &e : g70::effects()) {
        EffectSpec sp;
        sp.id = e.id;
        sp.name = e.name;
        sp.isOff = (e.id == 0);
        sp.alwaysRainbow = (e.id == 6 || e.id == 8);
        sp.usesSpeed = (e.id != 0 && e.id != 1);
        sp.usesDirection = (e.id == 5 || e.id == 10 || e.id == 11 || e.id == 16 || e.id == 18);
        sp.isReactive = (e.id == 2 || e.id == 3 || e.id == 13 || e.id == 14 || e.id == 15);
        sp.preview = previewForGalaxy70(e.id);
        effects_.push_back(std::move(sp));
    }
    loadDefaultTable();
}

void Galaxy70Backend::loadDefaultTable() {
    QFile f(QStringLiteral(":/galaxy70_perkey_backup.json"));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QByteArray raw = QByteArray::fromHex(
        QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("raw_table_hex")).toString().toLatin1());
    if (raw.size() != kSlots * 4) return;
    for (int n = 0; n < kSlots; ++n) {
        defaultTable_[size_t(n)] = {uint8_t(raw[n * 4 + 1]), uint8_t(raw[n * 4 + 2]), uint8_t(raw[n * 4 + 3])};
    }
}

DeviceInfo Galaxy70Backend::info() const {
    DeviceInfo d;
    d.id = "05ac_024f";
    d.name = "Galaxy 70";
    d.vid = 0x05ac;
    d.pid = 0x024f;
    d.backend = "galaxy70";
    d.transport = (link_ == hid::Link::Wired) ? "wired"
                : (link_ == hid::Link::Dongle) ? "dongle"
                : "none";
    d.battery = battery_;
    d.caps.hasPerKeyRgb = true;
    d.caps.hasEffects = true;
    d.caps.hasKeymap = false;
    d.caps.hasReadBack = (link_ != hid::Link::Dongle);
    d.caps.hasBattery = (link_ == hid::Link::Dongle);
    d.caps.maxBrightness = 5;
    d.caps.maxSpeed = 5;
    return d;
}

bool Galaxy70Backend::probe() {
    const hid::Link l = hid::probe();
    link_ = l;
    if (l == hid::Link::Wired) {
        battery_ = -1;
        try {
            if (auto w = Wired::open()) {
                w->connect();
                return true;
            }
        } catch (const std::exception &) {
            link_ = hid::Link::None;
            return false;
        }
        link_ = hid::Link::None;
        return false;
    }
    if (l == hid::Link::Dongle) {
        readBattery();
        return true;
    }
    battery_ = -1;
    return false;
}

int Galaxy70Backend::readBattery() {
    try {
        if (auto d = Dongle::open()) {
            if (auto b = d->battery()) {
                battery_ = *b;
                return battery_;
            }
        }
    } catch (const std::exception &) {
    }
    battery_ = -1;
    return -1;
}

std::vector<Rgb> Galaxy70Backend::defaultPerKeyColors() const {
    std::vector<Rgb> out;
    out.reserve(layout_.size());
    for (const auto &k : layout_) out.push_back(defaultTable_[size_t(k.slot)]);
    return out;
}

void Galaxy70Backend::applyPerKey(const std::vector<Rgb> &colors, int brightness) {
    // Preserve unused slots (e.g. status light bar) from defaultTable_
    std::array<Rgb, kSlots> full = defaultTable_;
    const size_t n = std::min(colors.size(), layout_.size());
    for (size_t i = 0; i < n; ++i) {
        full[size_t(layout_[i].slot)] = colors[i];
    }

    Table t{};
    for (int s = 0; s < kSlots; ++s) {
        t[size_t(s) * 4] = uint8_t(s);
        t[size_t(s) * 4 + 1] = full[size_t(s)].r;
        t[size_t(s) * 4 + 2] = full[size_t(s)].g;
        t[size_t(s) * 4 + 3] = full[size_t(s)].b;
    }

    if (auto wired = Wired::open()) {
        wired->uploadPerKeyTable(t, brightness);
        return;
    }
    auto d = Dongle::open();
    if (!d) throw DeviceError("Keyboard not found");
    std::map<int, Rgb> m;
    for (int s = 1; s < kSlots; ++s) m[s] = full[size_t(s)];
    d->applyPerKey(m, brightness);
}

std::vector<Rgb> Galaxy70Backend::readPerKey() {
    auto wired = Wired::open();
    if (!wired) throw DeviceError("Reading keys requires USB cable");
    const Table t = wired->readPerKeyTable();
    for (int s = 0; s < kSlots; ++s) {
        defaultTable_[size_t(s)] = {t[size_t(s) * 4 + 1], t[size_t(s) * 4 + 2], t[size_t(s) * 4 + 3]};
    }
    return defaultPerKeyColors();
}

void Galaxy70Backend::applyEffect(int effectId, Rgb color, int brightness, int speed,
                                  int direction, bool colorful) {
    auto wired = Wired::open();
    if (!wired) throw DeviceError("Built-in effects require USB cable");
    wired->setEffect(effectId, color, brightness, speed, direction, colorful);
}

}  // namespace g70
