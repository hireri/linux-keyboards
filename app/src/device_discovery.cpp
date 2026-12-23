#include "device_discovery.h"

#include "art_pack.h"
#include "backend_process.h"
#include "backend_via.h"
#include "definition_fetcher.h"
#include "preset_loader.h"

#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QUrl>
#include <hidapi.h>

#include <map>
#include <mutex>
#include <set>
#include <string>

namespace g70 {

namespace {

QString formatDeviceId(uint16_t vid, uint16_t pid) {
    return QStringLiteral("%1_%2")
        .arg(vid, 4, 16, QLatin1Char('0'))
        .arg(pid, 4, 16, QLatin1Char('0'))
        .toLower();
}

std::string normalizeDeviceFilter(const QString &filter) {
    QString normalized = filter.trimmed().toLower();
    normalized.replace(QLatin1Char(':'), QLatin1Char('_'));
    return normalized.toStdString();
}

}  // namespace

std::set<std::string> enumeratePluggedHidIds() {
    hid_init();
    hid_device_info *head = hid_enumerate(0, 0);
    std::set<std::string> ids;
    for (hid_device_info *dev = head; dev; dev = dev->next) {
        if (dev->vendor_id == 0 && dev->product_id == 0) continue;
        ids.insert(formatDeviceId(dev->vendor_id, dev->product_id).toStdString());
    }
    if (head) hid_free_enumeration(head);
    return ids;
}

bool isLogitechReceiverId(const std::string &deviceId) {
    if (deviceId.size() != 9 || deviceId.rfind("046d_", 0) != 0) return false;
    const std::string pid = deviceId.substr(5);
    return pid == "c52b" || pid == "c52f" || pid == "c531" || pid == "c532"
        || pid == "c534" || pid == "c537" || pid == "c539" || pid == "c53a"
        || pid == "c53d" || pid == "c53f" || pid == "c541" || pid == "c545"
        || pid == "c547" || pid == "c548";
}

std::vector<DiscoveredCandidate> discoverBackendCandidates(
    const QString &customPresetsDir,
    const QString &presetsRepoUrl,
    const QString &deviceIdFilter) {
    const std::string filterId = normalizeDeviceFilter(deviceIdFilter);
    const std::set<std::string> pluggedIds = enumeratePluggedHidIds();

    struct IndexEntry {
        std::string backend;
        QString name;
        QString relPath;
        bool hasArtPack = false;
    };
    std::map<std::string, IndexEntry> indexMap;
    const QString trimmedRepoUrl = presetsRepoUrl.trimmed();
    if (!trimmedRepoUrl.isEmpty()) {
        static std::mutex indexCacheMu;
        static QString cachedRepoUrl;
        static qint64 cachedIndexMtime = -1;
        static std::map<std::string, IndexEntry> cachedIndexMap;

        const QString indexPath = DefinitionFetcher::cachedPresetsDir() + QStringLiteral("/index.json");
        const QFileInfo indexFi(indexPath);
        const qint64 mtime = indexFi.exists() ? indexFi.lastModified().toMSecsSinceEpoch() : -1;
        const qint64 ageSecs = indexFi.exists() ? indexFi.lastModified().secsTo(QDateTime::currentDateTime()) : -1;
        const bool fileFresh = indexFi.exists() && ageSecs >= 0 && ageSecs < 6 * 3600;

        bool hit = false;
        if (fileFresh) {
            std::lock_guard<std::mutex> lk(indexCacheMu);
            if (cachedRepoUrl == trimmedRepoUrl && cachedIndexMtime == mtime && !cachedIndexMap.empty()) {
                indexMap = cachedIndexMap;
                hit = true;
            }
        }
        if (!hit) {
            const QByteArray idxBytes = DefinitionFetcher::fetchRemoteIndex(trimmedRepoUrl, false);
            const QJsonArray arr = QJsonDocument::fromJson(idxBytes).object().value(QStringLiteral("keyboards")).toArray();
            for (const QJsonValue &v : arr) {
                const QJsonObject o = v.toObject();
                const std::string kid = o.value(QStringLiteral("id")).toString().trimmed().toLower().toStdString();
                const std::string b = o.value(QStringLiteral("backend")).toString().trimmed().toLower().toStdString();
                if (!kid.empty() && !b.empty()) {
                    const QString relPath = o.value(QStringLiteral("path"))
                        .toString(QStringLiteral("keyboards/") + QString::fromStdString(kid)).trimmed();
                    indexMap[kid] = {
                        b,
                        o.value(QStringLiteral("name")).toString(QString::fromStdString(kid)),
                        relPath,
                        o.value(QStringLiteral("hasArtPack")).toBool(false),
                    };
                }
            }
            const QFileInfo updatedFi(indexPath);
            if (updatedFi.exists() && !indexMap.empty()) {
                std::lock_guard<std::mutex> lk(indexCacheMu);
                cachedRepoUrl = trimmedRepoUrl;
                cachedIndexMtime = updatedFi.lastModified().toMSecsSinceEpoch();
                cachedIndexMap = indexMap;
            }
        }
    }

    const bool hasLogitechBinary = !ProcessBackend::findDriverBinary("logitech_hidpp").isEmpty();
    std::vector<DiscoveredCandidate> out;

    for (const std::string &id : pluggedIds) {
        const bool isLogiReceiver = isLogitechReceiverId(id);
        if (!filterId.empty() && id != filterId) {
            // Wireless Logitech keyboards report a WPID (046d_4xxx) behind a receiver USB PID (046d_c5xx).
            if (!(isLogiReceiver && filterId.rfind("046d_", 0) == 0)) {
                continue;
            }
        }

        DiscoveredCandidate cand;
        cand.deviceId = id;
        cand.boardName = QString::fromStdString(id);

        BoardPreset preset;
        if (PresetLoader::loadById(id, preset, customPresetsDir)) {
            cand.backend = preset.backend;
            if (!preset.name.empty()) cand.boardName = QString::fromStdString(preset.name);
            cand.presetDir = preset.presetDir;
            const QString localArt = cand.presetDir + QStringLiteral("/art_base.png");
            if (QFileInfo::exists(localArt)) {
                cand.previewImageUrl = QUrl::fromLocalFile(localArt).toString();
            }
        }

        if (auto it = indexMap.find(id); it != indexMap.end()) {
            if (cand.backend.empty()) cand.backend = it->second.backend;
            if (cand.boardName == QString::fromStdString(id)) cand.boardName = it->second.name;
            if (cand.previewImageUrl.isEmpty() && it->second.hasArtPack && !presetsRepoUrl.trimmed().isEmpty()) {
                QString base = presetsRepoUrl.trimmed();
                if (!base.endsWith(QLatin1Char('/'))) base += QLatin1Char('/');
                QString rel = it->second.relPath;
                if (!rel.endsWith(QLatin1Char('/'))) rel += QLatin1Char('/');
                cand.previewImageUrl = base + rel + QStringLiteral("art_base.png");
            }
        }

        if (cand.backend.empty()) {
            if (isLogiReceiver) {
                cand.backend = "logitech_hidpp";
                cand.boardName = QStringLiteral("Logitech Wireless Keyboard (Receiver)");
            } else if (id.rfind("046d_", 0) == 0 && hasLogitechBinary) {
                cand.backend = "logitech_hidpp";
            }
        }

        if (cand.backend.empty() || cand.backend == "via") continue;
        out.push_back(std::move(cand));
    }
    return out;
}

std::unique_ptr<KeyboardBackend> discoverHeadlessBackend(const QString &deviceIdFilter) {
    QSettings settings(QStringLiteral("linux-keyboards"), QStringLiteral("Linux Keyboards"));
    const QString customPresetsDir = settings.value(QStringLiteral("presets/customDir"), QString()).toString();
    const QStringList presetRoots = {
        ArtPack::keyboardsDir(customPresetsDir),
        DefinitionFetcher::cachedPresetsDir(),
    };

    const std::string filterId = normalizeDeviceFilter(deviceIdFilter);
    const auto candidates = discoverBackendCandidates(customPresetsDir, QString(), deviceIdFilter);

    std::set<std::string> probedBackends;
    for (const auto &cand : candidates) {
        if (ProcessBackend::findDriverBinary(cand.backend).isEmpty()) continue;
        if (!probedBackends.insert(cand.backend + "|" + cand.presetDir.toStdString()).second) continue;

        auto backend = std::make_unique<ProcessBackend>(cand.backend);
        backend->setPresetsContext(cand.presetDir, presetRoots);
        if (backend->probe()) {
            if (filterId.empty() || backend->info().id == filterId) {
                return backend;
            }
        }
    }

    auto via = std::make_unique<ViaBackend>();
    if (via->probe()) {
        if (filterId.empty() || via->info().id == filterId) {
            return via;
        }
    }

    return nullptr;
}

bool isHidDevicePlugged(const std::string &deviceId) {
    if (deviceId.empty()) return false;
    const std::set<std::string> pluggedIds = enumeratePluggedHidIds();
    if (pluggedIds.count(deviceId) > 0) return true;
    // Wireless Logitech keyboards (046d_4xxx / 046d_bxxx) connect through a 046d_c5xx receiver.
    if (deviceId.rfind("046d_", 0) == 0) {
        for (const std::string &id : pluggedIds) {
            if (isLogitechReceiverId(id)) return true;
        }
    }
    return false;
}

}  // namespace g70
