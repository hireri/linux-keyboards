// Resolves keyboard visual art packs and optional manifest technical specs from:
//   1. Custom override dir or $LINUX_KEYBOARDS_PRESETS_DIR/<vid>_<pid>/
//   2. User data dir: ~/.local/share/linux-keyboards/keyboards/<vid>_<pid>/
//   3. Sibling development presets repo: ../linux-keyboard-presets/keyboards/<vid>_<pid>/
// Falls back to valid=false so the UI renders GenericKeyboard from layout geometry.
#pragma once

#include <QString>
#include <array>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace g70 {

struct ArtPack {
    bool valid = false;
    QString presetDir;
    QString manifestName;
    QString baseUrl;
    QString slotUrl;
    QString glowUrl;
    QString normalUrl;
    int width = 1596;
    int height = 640;
    std::map<int, std::array<double, 4>> keyRects;       // slot -> [x, y, w, h] normalised 0..1
    std::vector<std::pair<QString, QString>> specs;      // optional technical specs from manifest.json

    static QString keyboardsDir(const QString &customDir = QString());
    static ArtPack resolve(const std::string &deviceId,
                           bool forceGeneric = false,
                           const QString &customDir = QString());
};

}  // namespace g70
