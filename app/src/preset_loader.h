// Loads keyboard hardware descriptors (manifest.json + layout.json) from linux-keyboard-presets.
// Allows reusable protocol-family backends (e.g. bytetech_he) to support new boards purely via presets.
#pragma once

#include <QString>
#include <cstdint>
#include <string>
#include <vector>

#include "keyboard_device.h"

namespace g70 {

struct HidMatch {
    uint16_t usagePage = 0;
    uint16_t usage = 0;
    uint8_t reportId = 0;
    int reportLength = 64;
};

struct BoardPreset {
    std::string id;          // "vid_pid", e.g. "372e_103e"
    std::string name;        // "AULA HERO 68 HE"
    std::string backend;     // "bytetech_he"
    uint16_t vid = 0;
    uint16_t pid = 0;
    HidMatch hid;
    Capabilities caps;
    std::vector<KeySpec> layout;
    QString presetDir;
};

class PresetLoader {
public:
    // Scans installed presets dir + sibling development repo and returns all presets matching `backend`.
    static std::vector<BoardPreset> loadForBackend(const std::string &backend,
                                                   const QString &customDir = QString());

    // Loads a single preset by "vid_pid" id (returns false if not found or invalid).
    static bool loadById(const std::string &deviceId,
                         BoardPreset &out,
                         const QString &customDir = QString());
};

}  // namespace g70
