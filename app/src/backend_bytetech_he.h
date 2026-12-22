// Reusable ByteTech / Beiying Hall-Effect keyboard backend (e.g. AULA HERO 68 HE 372e:103e).
// Board-specific metadata, HID endpoints, capabilities, and key layouts are loaded from
// linux-keyboard-presets (manifest.json + layout.json) via PresetLoader.
//
// Wire protocol reference: Apache-2.0 OpenAula (shizunavn/OpenAula) ByteTech/HERO68 protocol.
#pragma once

#include <QString>
#include <cstdint>
#include <string>
#include <vector>

#include "keyboard_device.h"
#include "preset_loader.h"

namespace g70 {

class ByteTechHeBackend : public KeyboardBackend {
public:
    ByteTechHeBackend();

    void setCustomPresetsDir(const QString &dir);
    void reloadPresets();
    bool activatePresetById(const std::string &deviceId);

    DeviceInfo info() const override;
    const std::vector<KeySpec> &layout() const override { return activePreset_.layout; }
    const std::vector<EffectSpec> &effects() const override { return effects_; }

    bool probe() override;

    void applyEffect(int effectId, Rgb color, int brightness, int speed,
                     int direction, bool colorful) override;

    // Hall-Effect Actuation, Rapid Trigger & Deadzone
    std::vector<KeyActuation> readActuationAll() override;
    void applyActuation(const std::vector<int> &keyIndices, const KeyActuation &cfg) override;

    // Live Hall travel
    std::vector<double> pollLiveTravel() override;
    void stopLiveTravel() override;

    // SOCD / Snap Tap
    std::vector<SocdPair> readSocdPairs() override;
    void setSocdPair(int keyA, int keyB, int mode) override;
    void removeSocdKey(int keyIndex) override;

    // Device / Performance settings
    int readPollingRate() override;
    void setPollingRate(int hz) override;
    int readActiveProfile() override;
    void setActiveProfile(int slot) override;
    bool readWinLock() override;
    void setWinLock(bool locked) override;
    bool readMacMode() override;
    void setMacMode(bool isMac) override;

private:
    struct DecodedReport {
        uint8_t command = 0;
        uint8_t zone = 0;
        uint8_t reserved = 0;
        uint8_t total = 0;
        uint8_t sequence = 0;
        uint8_t dataLength = 0;
        std::vector<uint8_t> data;
        bool checksumValid = false;
    };

    std::vector<uint8_t> buildReport(uint8_t command, uint8_t zone, uint8_t reserved,
                                     const std::vector<uint8_t> &data) const;
    DecodedReport sendAndReceive(const std::vector<uint8_t> &report,
                                 uint8_t expectedCmd,
                                 int timeoutMs = 400);
    void probePrecision();
    uint16_t mmToUnits(double mm) const;
    double unitsToMm(uint16_t units) const;
    int indexOfHwPos(int hwPos) const;

    QString customPresetsDir_;
    std::vector<BoardPreset> presets_;
    BoardPreset activePreset_;
    std::vector<EffectSpec> effects_;
    std::string path_;
    bool connected_ = false;
    bool liveTravelActive_ = false;
    double distanceUnitMm_ = 0.01;
};

}  // namespace g70
