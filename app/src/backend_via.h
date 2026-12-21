// QMK/VIA Raw HID backend (usage page 0xFF60, usage 0x0061, VIA protocol v9-v12).
// Supports dynamic keymap layers, keycode remapping, and QMK RGB Matrix / RGBLight lighting.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "keyboard_device.h"

namespace g70 {

class ViaBackend : public KeyboardBackend {
public:
    ViaBackend();

    DeviceInfo info() const override;
    const std::vector<KeySpec> &layout() const override { return layout_; }
    const std::vector<EffectSpec> &effects() const override { return effects_; }

    bool probe() override;
    void applyEffect(int effectId, Rgb color, int brightness, int speed,
                     int direction, bool colorful) override;

    int layerCount() const override { return layers_; }
    std::vector<uint16_t> readKeymapLayer(int layer) override;
    void setKeycode(int layer, int row, int col, uint16_t keycode) override;

    // Helpers for QMK keycode display/selection
    static std::string keycodeLabel(uint16_t kc);
    static const std::vector<std::pair<uint16_t, std::string>> &commonKeycodes();

private:
    bool loadViaJson(const std::string &id);
    void buildGenericGridLayout(int rows, int cols);
    std::vector<uint8_t> sendCommand(const std::vector<uint8_t> &payload);

    std::string path_;
    std::string id_;
    std::string name_ = "VIA Keyboard";
    uint16_t vid_ = 0, pid_ = 0;
    int protocolVersion_ = 0;
    int layers_ = 4;
    int matrixRows_ = 5;
    int matrixCols_ = 14;
    bool connected_ = false;
    bool hasRgbMatrix_ = false;
    std::vector<KeySpec> layout_;
    std::vector<EffectSpec> effects_;
};

}  // namespace g70
