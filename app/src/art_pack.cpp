#include "art_pack.h"
#include "definition_fetcher.h"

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

QString formatSpecKey(const QString &raw) {
    if (raw.isEmpty()) return raw;
    QString out;
    out.reserve(raw.size() + 4);
    for (int i = 0; i < raw.size(); ++i) {
        const QChar ch = raw[i];
        if (ch == QLatin1Char('_') || ch == QLatin1Char('-')) {
            out.append(QLatin1Char(' '));
            continue;
        }
        if (i == 0) {
            out.append(ch.toUpper());
        } else if (ch.isUpper() && raw[i - 1].isLower()) {
            out.append(QLatin1Char(' '));
            out.append(ch);
        } else {
            out.append(ch);
        }
    }
    return out;
}

void loadManifestMetadata(const QString &dir, ArtPack &pack) {
    QFile f(dir + QStringLiteral("/manifest.json"));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    if (root.contains(QStringLiteral("name"))) {
        pack.manifestName = root.value(QStringLiteral("name")).toString();
    }
    const QJsonObject specsObj = root.value(QStringLiteral("specs")).toObject();
    if (!specsObj.isEmpty()) {
        pack.specs.clear();
        for (auto it = specsObj.begin(); it != specsObj.end(); ++it) {
            QString val;
            if (it.value().isString()) val = it.value().toString();
            else if (it.value().isDouble()) val = QString::number(it.value().toDouble());
            else if (it.value().isBool()) val = it.value().toBool() ? QStringLiteral("Yes") : QStringLiteral("No");
            if (!val.isEmpty()) {
                pack.specs.emplace_back(formatSpecKey(it.key()), val);
            }
        }
    }
}

bool tryLoadFromDir(const QString &dir, bool forceGeneric, ArtPack &pack) {
    if (!QDir(dir).exists()) return false;
    pack.presetDir = dir;
    loadManifestMetadata(dir, pack);

    if (forceGeneric) {
        pack.valid = false;
        return !pack.manifestName.isEmpty() || !pack.specs.empty();
    }

    const QString basePath = dir + QStringLiteral("/art_base.png");
    const QString slotPath = dir + QStringLiteral("/art_slot.png");
    const QString glowPath = dir + QStringLiteral("/art_glow.png");
    const QString normalPath = dir + QStringLiteral("/art_normal.png");
    const QString rectsPath = dir + QStringLiteral("/keyrects.json");

    if (!QFileInfo::exists(basePath) || !QFileInfo::exists(slotPath) ||
        !QFileInfo::exists(glowPath) || !QFileInfo::exists(normalPath) ||
        !loadRectsFile(rectsPath, pack.keyRects)) {
        return !pack.manifestName.isEmpty() || !pack.specs.empty();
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

QString ArtPack::keyboardsDir(const QString &customDir) {
    if (!customDir.trimmed().isEmpty()) return customDir.trimmed();
    const QString overrideDir = qEnvironmentVariable("LINUX_KEYBOARDS_PRESETS_DIR");
    if (!overrideDir.isEmpty()) return overrideDir;
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
         + QStringLiteral("/linux-keyboards/keyboards");
}

ArtPack ArtPack::resolve(const std::string &deviceId, bool forceGeneric, const QString &customDir) {
    ArtPack pack;
    if (deviceId.empty()) return pack;

    const bool genericOnly = forceGeneric || qEnvironmentVariableIntValue("LINUX_KEYBOARDS_FORCE_GENERIC") != 0;
    const QString id = QString::fromStdString(deviceId);

    // 1. Installed preset in ~/.local/share/linux-keyboards/keyboards/<vid>_<pid>/ (or override)
    if (tryLoadFromDir(keyboardsDir(customDir) + QLatin1Char('/') + id, genericOnly, pack)) {
        return pack;
    }

    // 2. Sibling development presets repo: ../linux-keyboard-presets/keyboards/<vid>_<pid>/
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList devCandidates = {
        QDir::cleanPath(appDir + QStringLiteral("/../../../linux-keyboard-presets/keyboards/") + id),
        QDir::cleanPath(appDir + QStringLiteral("/../../linux-keyboard-presets/keyboards/") + id),
    };
    for (const QString &cand : devCandidates) {
        if (tryLoadFromDir(cand, genericOnly, pack)) return pack;
    }

    // 3. Downloaded runtime cache: ~/.cache/linux-keyboards/presets/<vid>_<pid>/
    if (tryLoadFromDir(DefinitionFetcher::cachedPresetsDir() + QLatin1Char('/') + id, genericOnly, pack)) {
        return pack;
    }

    return pack;
}

}  // namespace g70
