// Abstract keyboard device interface: decouples UI & lighting engine from hardware protocols.
// Backends implement this for Galaxy 70 (Sonix USB/2.4GHz), QMK/VIA Raw HID, etc.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "driver.h"  // g70::Rgb

namespace g70 {

struct KeySpec {
    std::string label;
    int slot = 0;       // LED slot index (1..143) or sequential index for generic/VIA boards
    int row = 0;        // Matrix row (for VIA keymap)
    int col = 0;        // Matrix column (for VIA keymap)
    double x = 0.0;     // Position in keycap units (1U = 1.0)
    double y = 0.0;
    double w = 1.0;
    double h = 1.0;
};

enum class PreviewKind {
    None,
    Off,
    Solid,
    ReactiveKey,
    ReactiveFadeOff,
    Twinkle,
    Rain,
    RainbowWave,
    Breathing,
    SpectrumCycle,
    RippleOut,
    ScrollingWave,
    Marquee,
    Pinwheel,
    ReactiveRing,
    ReactiveRowBeam,
    ReactiveRipple,
    DiagonalWave,
    CenterPulse,
    DiagonalBand,
    Scanner,
    AlphasMods,
    GradientUD,
    GradientLR,
};

struct EffectSpec {
    int id = 0;
    std::string name;
    bool isOff = false;
    bool alwaysRainbow = false;
    bool usesSpeed = true;
    bool usesDirection = false;
    bool isReactive = false;
    PreviewKind preview = PreviewKind::None;
};

struct Capabilities {
    bool hasPerKeyRgb = false;
    bool hasEffects = false;
    bool hasKeymap = false;
    bool hasReadBack = false;
    bool hasBattery = false;
    int maxBrightness = 5;
    int maxSpeed = 5;
};

struct DeviceInfo {
    std::string id;          // "vid_pid", e.g. "05ac_024f"
    std::string name;        // Human-readable name, e.g. "Galaxy 70"
    uint16_t vid = 0;
    uint16_t pid = 0;
    std::string backend;     // "galaxy70" | "via"
    std::string transport;   // "wired" | "dongle" | "none"
    int battery = -1;
    Capabilities caps;
};

class KeyboardBackend {
public:
    virtual ~KeyboardBackend() = default;

    virtual DeviceInfo info() const = 0;
    virtual const std::vector<KeySpec> &layout() const = 0;
    virtual const std::vector<EffectSpec> &effects() const = 0;

    // Lightweight presence/status check (safe to call from worker thread)
    virtual bool probe() = 0;
    virtual int readBattery() { return -1; }

    // Per-key RGB (indexed by layout() key index)
    virtual void applyPerKey(const std::vector<Rgb> &colors, int brightness) {
        (void)colors; (void)brightness;
    }
    virtual std::vector<Rgb> readPerKey() { return {}; }
    virtual std::vector<Rgb> defaultPerKeyColors() const {
        return std::vector<Rgb>(layout().size(), Rgb{0, 0, 0});
    }

    // Built-in lighting effects
    virtual void applyEffect(int effectId, Rgb color, int brightness, int speed,
                             int direction, bool colorful) {
        (void)effectId; (void)color; (void)brightness;
        (void)speed; (void)direction; (void)colorful;
    }

    // VIA dynamic keymap
    virtual int layerCount() const { return 0; }
    virtual std::vector<uint16_t> readKeymapLayer(int layer) {
        (void)layer;
        return {};
    }
    virtual void setKeycode(int layer, int row, int col, uint16_t keycode) {
        (void)layer; (void)row; (void)col; (void)keycode;
    }
};

}  // namespace g70
