// Resolves keyboard visual art packs from:
//   1. User data dir: ~/.local/share/linux-keyboards/keyboards/<vid>_<pid>/
//   2. Sibling development presets repo: ../linux-keyboard-presets/keyboards/<vid>_<pid>/
// Falls back to valid=false so the UI renders GenericKeyboard from layout geometry.
#pragma once

#include <QString>
#include <array>
#include <map>
#include <string>

namespace g70 {

struct ArtPack {
    bool valid = false;
    QString baseUrl;
    QString slotUrl;
    QString glowUrl;
    QString normalUrl;
    int width = 1596;
    int height = 640;
    std::map<int, std::array<double, 4>> keyRects;  // slot -> [x, y, w, h] normalised 0..1

    static QString keyboardsDir();
    static ArtPack resolve(const std::string &deviceId);
};

}  // namespace g70
