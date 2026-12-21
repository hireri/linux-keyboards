// Galaxy 70 hardware backend (Sonix wired USB + 2.4 GHz dongle).
#pragma once

#include <array>
#include <vector>

#include "keyboard_device.h"

namespace g70 {

class Galaxy70Backend : public KeyboardBackend {
public:
    Galaxy70Backend();

    DeviceInfo info() const override;
    const std::vector<KeySpec> &layout() const override { return layout_; }
    const std::vector<EffectSpec> &effects() const override { return effects_; }

    bool probe() override;
    int readBattery() override;

    void applyPerKey(const std::vector<Rgb> &colors, int brightness) override;
    std::vector<Rgb> readPerKey() override;
    std::vector<Rgb> defaultPerKeyColors() const override;

    void applyEffect(int effectId, Rgb color, int brightness, int speed,
                     int direction, bool colorful) override;

private:
    void loadDefaultTable();

    std::vector<KeySpec> layout_;
    std::vector<EffectSpec> effects_;
    std::array<Rgb, kSlots> defaultTable_{};
    hid::Link link_ = hid::Link::None;
    int battery_ = -1;
};

}  // namespace g70
