// Abstract keyboard device interface: decouples UI & lighting engine from hardware protocols.
// Built-in: QMK/VIA Raw HID. External protocols run via ProcessBackend (lk-driver-<backend>).
#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace g70 {

struct Rgb {
    uint8_t r = 0, g = 0, b = 0;
};

constexpr int kSlots = 144;

class DeviceError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct KeySpec {
    std::string label;
    int slot = 0;       // LED slot index (1..143) or sequential index for generic/VIA boards
    int row = 0;        // Matrix row (for VIA keymap)
    int col = 0;        // Matrix column (for VIA keymap)
    double x = 0.0;     // Position in keycap units (1U = 1.0)
    double y = 0.0;
    double w = 1.0;
    double h = 1.0;
    int hwPos = 0;      // Hardware physical key position (for HE / ByteTech / OEM protocols)
};

struct KeyActuation {
    double actuationMm = 2.0;
    bool rapidTrigger = false;
    double rtPressMm = 0.30;
    double rtReleaseMm = 0.30;
    double deadzoneTopMm = 0.10;
    double deadzoneBottomMm = 0.10;
    bool deadzoneEnabled = true;
};

struct SocdPair {
    int keyA = -1;      // Layout index of key A
    int keyB = -1;      // Layout index of key B
    int mode = 1;       // 0 = Neutral, 1 = Last Input Priority, 2 = Key A Priority, 3 = Key B Priority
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

struct LightBarState {
    int effectId = 0;
    Rgb color{255, 255, 255};
    int brightness = 4;
    int speed = 3;
    bool colorful = false;
};

struct Capabilities {
    bool hasPerKeyRgb = false;
    bool hasEffects = false;
    bool hasLightBar = false;
    bool hasKeymap = false;
    bool hasReadBack = false;
    bool hasBattery = false;
    int maxBrightness = 5;
    int maxSpeed = 5;
    int lightBarMaxBrightness = 4;
    int lightBarMaxSpeed = 5;

    // Hall-Effect / Analog & Performance capabilities
    bool hasActuation = false;
    bool hasRapidTrigger = false;
    bool hasDeadzone = false;
    bool hasLiveTravel = false;
    bool hasSocd = false;
    bool hasPollingRate = false;
    int profileCount = 0;
    double minTravelMm = 0.1;
    double maxTravelMm = 3.4;
    double travelStepMm = 0.01;
    std::vector<int> pollingRates;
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

    // Secondary lighting zone (e.g., front/side neon light bar)
    virtual const std::vector<EffectSpec> &lightBarEffects() const {
        static const std::vector<EffectSpec> kEmpty;
        return kEmpty;
    }
    virtual LightBarState readLightBar() { return {}; }
    virtual void applyLightBar(int effectId, Rgb color, int brightness, int speed, bool colorful) {
        (void)effectId; (void)color; (void)brightness; (void)speed; (void)colorful;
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

    // Hall-Effect Actuation, Rapid Trigger & Deadzone (indexed 1:1 with layout())
    virtual std::vector<KeyActuation> readActuationAll() { return {}; }
    virtual void applyActuation(const std::vector<int> &keyIndices, const KeyActuation &cfg) {
        (void)keyIndices; (void)cfg;
    }

    // Live Hall travel polling (returns travel in mm aligned 1:1 with layout())
    virtual std::vector<double> pollLiveTravel() { return {}; }
    virtual void stopLiveTravel() {}

    // SOCD / Snap Tap pairs
    virtual std::vector<SocdPair> readSocdPairs() { return {}; }
    virtual void setSocdPair(int keyA, int keyB, int mode) {
        (void)keyA; (void)keyB; (void)mode;
    }
    virtual void removeSocdKey(int keyIndex) { (void)keyIndex; }

    // Device / Performance settings
    virtual int readPollingRate() { return 0; }
    virtual void setPollingRate(int hz) { (void)hz; }
    virtual int readActiveProfile() { return 0; }
    virtual void setActiveProfile(int slot) { (void)slot; }
    virtual bool readWinLock() { return false; }
    virtual void setWinLock(bool locked) { (void)locked; }
    virtual bool readMacMode() { return false; }
    virtual void setMacMode(bool isMac) { (void)isMac; }
};

}  // namespace g70
