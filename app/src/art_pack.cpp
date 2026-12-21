#include "art_pack.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUrl>

namespace g70 {

namespace {

bool loadRectsFile(const QString &path, std::map<int, std::array<double, 4>> &out) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    out.clear();
    for (auto it = root.begin(); it != root.end(); ++it) {
        const QJsonArray a = it.value().toArray();
        if (a.size() != 4) continue;
        bool ok = false;
        const int slot = it.key().toInt(&ok);
        if (ok) out[slot] = {a[0].toDouble(), a[1].toDouble(), a[2].toDouble(), a[3].toDouble()};
    }
    return !out.empty();
}

bool tryLoadFromDir(const QString &dir, ArtPack &pack) {
    const QString basePath = dir + QStringLiteral("/art_base.png");
    const QString slotPath = dir + QStringLiteral("/art_slot.png");
    const QString glowPath = dir + QStringLiteral("/art_glow.png");
    const QString normalPath = dir + QStringLiteral("/art_normal.png");
    const QString rectsPath = dir + QStringLiteral("/keyrects.json");

    if (!QFileInfo::exists(basePath) || !QFileInfo::exists(slotPath) ||
        !QFileInfo::exists(glowPath) || !QFileInfo::exists(normalPath) ||
        !loadRectsFile(rectsPath, pack.keyRects)) {
        return false;
    }

    pack.baseUrl = QUrl::fromLocalFile(basePath).toString();
    pack.slotUrl = QUrl::fromLocalFile(slotPath).toString();
    pack.glowUrl = QUrl::fromLocalFile(glowPath).toString();
    pack.normalUrl = QUrl::fromLocalFile(normalPath).toString();
    const QSize sz = QImageReader(basePath).size();
    if (sz.isValid()) {
        pack.width = sz.width();
        pack.height = sz.height();
    }
    pack.valid = true;
    return true;
}

}  // namespace

QString ArtPack::keyboardsDir() {
    const QString overrideDir = qEnvironmentVariable("LINUX_KEYBOARDS_PRESETS_DIR");
    if (!overrideDir.isEmpty()) return overrideDir;
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
         + QStringLiteral("/linux-keyboards/keyboards");
}

ArtPack ArtPack::resolve(const std::string &deviceId) {
    ArtPack pack;
    if (deviceId.empty() || qEnvironmentVariableIntValue("LINUX_KEYBOARDS_FORCE_GENERIC") != 0) {
        return pack;
    }

    const QString id = QString::fromStdString(deviceId);

    // 1. Installed preset in ~/.local/share/linux-keyboards/keyboards/<vid>_<pid>/ (or $LINUX_KEYBOARDS_PRESETS_DIR)
    if (tryLoadFromDir(keyboardsDir() + QLatin1Char('/') + id, pack)) {
        return pack;
    }

    // 2. Sibling development presets repo: ../linux-keyboard-presets/keyboards/<vid>_<pid>/
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList devCandidates = {
        QDir::cleanPath(appDir + QStringLiteral("/../../../linux-keyboard-presets/keyboards/") + id),
        QDir::cleanPath(appDir + QStringLiteral("/../../linux-keyboard-presets/keyboards/") + id),
    };
    for (const QString &cand : devCandidates) {
        if (tryLoadFromDir(cand, pack)) return pack;
    }

    return pack;
}

}  // namespace g70
