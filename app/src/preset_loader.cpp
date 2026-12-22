#include "preset_loader.h"

#include "art_pack.h"
#include "definition_fetcher.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <set>

namespace g70 {

namespace {

uint16_t parseHex16(const QJsonValue &val, uint16_t fallback = 0) {
    if (val.isDouble()) return uint16_t(val.toInt(fallback));
    const QString s = val.toString().trimmed();
    if (s.isEmpty()) return fallback;
    bool ok = false;
    const uint v = s.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)
                       ? s.mid(2).toUInt(&ok, 16)
                       : s.toUInt(&ok, 16);
    return ok ? uint16_t(v) : fallback;
}

bool loadLayoutFile(const QString &path, std::vector<KeySpec> &out) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    const QJsonArray keys = root.value(QStringLiteral("keys")).toArray();
    if (keys.isEmpty()) return false;

    out.clear();
    out.reserve(size_t(keys.size()));
    int seq = 1;
    for (const QJsonValue &v : keys) {
        const QJsonObject o = v.toObject();
        KeySpec ks;
        ks.label = o.value(QStringLiteral("label")).toString().toStdString();
        ks.slot = o.value(QStringLiteral("slot")).toInt(seq);
        ks.row = o.value(QStringLiteral("row")).toInt(0);
        ks.col = o.value(QStringLiteral("col")).toInt(0);
        ks.hwPos = o.value(QStringLiteral("pos")).toInt(seq);
        ks.x = o.value(QStringLiteral("x")).toDouble(0.0);
        ks.y = o.value(QStringLiteral("y")).toDouble(0.0);
        ks.w = o.value(QStringLiteral("w")).toDouble(1.0);
        ks.h = o.value(QStringLiteral("h")).toDouble(1.0);
        out.push_back(std::move(ks));
        ++seq;
    }
    return !out.empty();
}

bool loadPresetDir(const QString &dirPath, BoardPreset &out) {
    QFile mf(dirPath + QStringLiteral("/manifest.json"));
    if (!mf.open(QIODevice::ReadOnly)) return false;
    const QJsonObject root = QJsonDocument::fromJson(mf.readAll()).object();
    if (root.isEmpty()) return false;

    BoardPreset p;
    p.presetDir = dirPath;
    p.id = root.value(QStringLiteral("id")).toString().trimmed().toLower().toStdString();
    p.name = root.value(QStringLiteral("name")).toString().trimmed().toStdString();
    p.backend = root.value(QStringLiteral("backend")).toString().trimmed().toStdString();
    p.vid = parseHex16(root.value(QStringLiteral("vendorId")));
    p.pid = parseHex16(root.value(QStringLiteral("productId")));
    if (p.id.empty() || p.backend.empty()) return false;

    const QJsonObject hidObj = root.value(QStringLiteral("hid")).toObject();
    if (!hidObj.isEmpty()) {
        p.hid.usagePage = parseHex16(hidObj.value(QStringLiteral("usagePage")));
        p.hid.usage = parseHex16(hidObj.value(QStringLiteral("usage")));
        p.hid.reportId = uint8_t(hidObj.value(QStringLiteral("reportId")).toInt(0));
        p.hid.reportLength = hidObj.value(QStringLiteral("reportLength")).toInt(64);
    }

    const QJsonObject capsObj = root.value(QStringLiteral("capabilities")).toObject();
    if (!capsObj.isEmpty()) {
        p.caps.hasPerKeyRgb = capsObj.value(QStringLiteral("perKeyRgb")).toBool(false);
        p.caps.hasEffects = capsObj.value(QStringLiteral("effects")).toBool(false);
        p.caps.hasKeymap = capsObj.value(QStringLiteral("keymap")).toBool(false);
        p.caps.hasReadBack = capsObj.value(QStringLiteral("readBack")).toBool(false);
        p.caps.hasBattery = capsObj.value(QStringLiteral("battery")).toBool(false);
        p.caps.hasActuation = capsObj.value(QStringLiteral("actuation")).toBool(false);
        p.caps.hasRapidTrigger = capsObj.value(QStringLiteral("rapidTrigger")).toBool(false);
        p.caps.hasDeadzone = capsObj.value(QStringLiteral("deadzone")).toBool(false);
        p.caps.hasLiveTravel = capsObj.value(QStringLiteral("liveTravel")).toBool(false);
        p.caps.hasSocd = capsObj.value(QStringLiteral("socd")).toBool(false);
        p.caps.hasPollingRate = capsObj.value(QStringLiteral("pollingRate")).toBool(false);
        p.caps.profileCount = capsObj.value(QStringLiteral("profiles")).toInt(0);
        p.caps.minTravelMm = capsObj.value(QStringLiteral("minTravelMm")).toDouble(0.1);
        p.caps.maxTravelMm = capsObj.value(QStringLiteral("maxTravelMm")).toDouble(3.4);
        p.caps.travelStepMm = capsObj.value(QStringLiteral("stepMm")).toDouble(0.01);
        for (const QJsonValue &rv : capsObj.value(QStringLiteral("pollingRates")).toArray()) {
            const int hz = rv.toInt(0);
            if (hz > 0) p.caps.pollingRates.push_back(hz);
        }
    }

    loadLayoutFile(dirPath + QStringLiteral("/layout.json"), p.layout);
    out = std::move(p);
    return true;
}

QStringList candidateRoots(const QString &customDir) {
    QStringList roots;
    roots << ArtPack::keyboardsDir(customDir);
    const QString appDir = QCoreApplication::applicationDirPath();
    roots << QDir::cleanPath(appDir + QStringLiteral("/../../../linux-keyboard-presets/keyboards"));
    roots << QDir::cleanPath(appDir + QStringLiteral("/../../linux-keyboard-presets/keyboards"));
    roots << DefinitionFetcher::cachedPresetsDir();
    return roots;
}

}  // namespace

std::vector<BoardPreset> PresetLoader::loadForBackend(const std::string &backend,
                                                      const QString &customDir) {
    std::vector<BoardPreset> result;
    std::set<std::string> seenIds;

    for (const QString &rootPath : candidateRoots(customDir)) {
        QDir root(rootPath);
        if (!root.exists()) continue;
        const QStringList entries = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &entry : entries) {
            BoardPreset p;
            if (!loadPresetDir(root.filePath(entry), p)) continue;
            if (p.backend != backend) continue;
            if (seenIds.count(p.id)) continue;
            seenIds.insert(p.id);
            result.push_back(std::move(p));
        }
    }
    return result;
}

bool PresetLoader::loadById(const std::string &deviceId,
                            BoardPreset &out,
                            const QString &customDir) {
    const QString id = QString::fromStdString(deviceId).trimmed().toLower();
    if (id.isEmpty()) return false;
    for (const QString &rootPath : candidateRoots(customDir)) {
        const QString dirPath = rootPath + QLatin1Char('/') + id;
        if (loadPresetDir(dirPath, out)) return true;
    }
    return false;
}

}  // namespace g70
