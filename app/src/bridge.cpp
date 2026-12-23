#include "bridge.h"
#include "definition_fetcher.h"
#include "device_discovery.h"
#include "hid_lock.h"
#include "preset_loader.h"
#include "profile_store.h"

#include <QClipboard>
#include <QColor>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QProcess>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <hidapi.h>

namespace {

template <typename Fn>
void onMain(Bridge *self, Fn fn) {
    QMetaObject::invokeMethod(self, std::move(fn), Qt::QueuedConnection);
}

inline double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

QString deviceIdHex(uint16_t vid, uint16_t pid) {
    return QStringLiteral("%1_%2")
        .arg(vid, 4, 16, QLatin1Char('0'))
        .arg(pid, 4, 16, QLatin1Char('0'))
        .toLower();
}

std::pair<double, double> layoutExtent(const std::vector<g70::KeySpec> &layout) {
    double maxX = 1.0, maxY = 1.0;
    for (const auto &k : layout) {
        maxX = std::max(maxX, k.x + k.w);
        maxY = std::max(maxY, k.y + k.h);
    }
    return {maxX, maxY};
}

std::array<double, 4> keyRectFor(const g70::ArtPack &artPack, const g70::KeySpec &key,
                                 double maxX, double maxY) {
    const auto it = artPack.keyRects.find(key.slot);
    if (it != artPack.keyRects.end()) return it->second;
    return {key.x / maxX, key.y / maxY, key.w / maxX, key.h / maxY};
}

QStringList keycodeLabels(const std::vector<uint16_t> &codes) {
    QStringList labels;
    labels.reserve(int(codes.size()));
    for (uint16_t kc : codes) {
        labels << QString::fromStdString(g70::ViaBackend::keycodeLabel(kc));
    }
    return labels;
}

}  // namespace

LutProvider::LutProvider(Bridge *bridge) : QQuickImageProvider(QQuickImageProvider::Image), bridge_(bridge) {}

QImage LutProvider::requestImage(const QString &id, QSize *size, const QSize &) {
    const QString base = id.section(QLatin1Char('?'), 0, 0);
    QImage img;
    if (base == QLatin1String("lutprev")) img = bridge_->lutPrevImage();
    else if (base == QLatin1String("preview")) img = bridge_->previewLutImage();
    else if (base == QLatin1String("lightmap")) img = bridge_->lightmapImage();
    else if (base == QLatin1String("lightmapprev")) img = bridge_->lightmapPrevImage();
    else if (base == QLatin1String("previewlightmap")) img = bridge_->previewLightmapImage();
    else img = bridge_->lutImage();
    if (size) *size = img.size();
    return img;
}

Bridge::Bridge(QObject *parent)
    : QObject(parent),
      via_(std::make_unique<g70::ViaBackend>()) {
    loadSettings();

    lut_ = QImage(g70::kSlots, 1, QImage::Format_RGBA8888);
    lut_.fill(Qt::black);
    lutPrev_ = lut_;
    previewLut_ = lut_;
    lightmap_ = QImage(160, 64, QImage::Format_RGBA8888);
    lightmap_.fill(Qt::black);
    lightmapPrev_ = lightmap_;
    previewLightmap_ = lightmap_;

    previewClock_.start();
    previewTimer_.setInterval(33);
    connect(&previewTimer_, &QTimer::timeout, this, &Bridge::renderEffectFrame);

    liveTravelTimer_.setInterval(65);
    connect(&liveTravelTimer_, &QTimer::timeout, this, [this] {
        if (!liveTravelActive_ || !active_ || offlinePreview_) return;
        submit(QStringLiteral("live_travel"), [this]() -> QString {
            if (!active_ || offlinePreview_) return {};
            auto depths = active_->pollLiveTravel();
            QVariantList out;
            out.reserve(int(depths.size()));
            for (double mm : depths) out << mm;
            onMain(this, [this, out] {
                liveTravel_ = out;
                emit liveTravelChanged();
            });
            return {};
        });
    });

    connect(&presetsWatcher_, &QFileSystemWatcher::directoryChanged, this, [this] {
        emit presetsFolderChanged();
    });
    connect(&presetLab_, &g70::PresetLabService::buildLog, this, &Bridge::presetBuildLog);
    connect(&presetLab_, &g70::PresetLabService::buildFinished, this,
            [this](bool ok, const QString &devId, const QString &presetDir, const QString &msg) {
                if (ok) reloadPresets();
                emit presetBuildFinished(ok, devId, presetDir, msg);
            });
    themeSyncDebounce_.setSingleShot(true);
    themeSyncDebounce_.setInterval(450);
    connect(&themeSyncDebounce_, &QTimer::timeout, this, &Bridge::onSystemThemeFilesChanged);
    connect(&themeSyncWatcher_, &QFileSystemWatcher::fileChanged, this, [this] { themeSyncDebounce_.start(); });
    connect(&themeSyncWatcher_, &QFileSystemWatcher::directoryChanged, this, [this] { themeSyncDebounce_.start(); });

    lastExternalStateTs_ = QDateTime::currentMSecsSinceEpoch();
    externalStateDebounce_.setSingleShot(true);
    externalStateDebounce_.setInterval(30);
    connect(&externalStateDebounce_, &QTimer::timeout, this, &Bridge::pollExternalLightingState);
    connect(&externalStateWatcher_, &QFileSystemWatcher::fileChanged, this, [this] {
        externalStateDebounce_.start();
    });
    connect(&externalStateWatcher_, &QFileSystemWatcher::directoryChanged, this, [this] {
        externalStateDebounce_.start();
    });

    migrateLegacyCachedPresets();
    migrateLegacyCachedDrivers();
    updatePresetsWatcher();
    updateThemeSyncWatcher();
    updateExternalStateWatcher();

    thread_ = std::thread(&Bridge::workerLoop, this);
}

void Bridge::migrateLegacyCachedPresets() {
    const QString legacyRootPath = g70::DefinitionFetcher::cachedPresetsDir();
    const QString destRootPath = keyboardsDir();
    QDir legacyRoot(legacyRootPath);
    if (!legacyRoot.exists()) return;

    QDir().mkpath(destRootPath);
    const QStringList dirs = legacyRoot.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &entry : dirs) {
        const QString srcDir = legacyRoot.filePath(entry);
        if (!QFileInfo::exists(srcDir + QStringLiteral("/manifest.json"))) continue;

        const QString dstDir = destRootPath + QLatin1Char('/') + entry;
        if (QFileInfo::exists(dstDir + QStringLiteral("/manifest.json"))) {
            QDir(srcDir).removeRecursively();
            continue;
        }
        QDir().mkpath(dstDir);
        bool allCopied = true;
        for (const QFileInfo &fi : QDir(srcDir).entryInfoList(QDir::Files | QDir::NoDotAndDotDot)) {
            const QString dstFile = dstDir + QLatin1Char('/') + fi.fileName();
            QFile::remove(dstFile);
            if (!QFile::copy(fi.absoluteFilePath(), dstFile)) allCopied = false;
        }
        if (allCopied) {
            QFile marker(dstDir + QStringLiteral("/.online"));
            if (marker.open(QIODevice::WriteOnly | QIODevice::Truncate)) marker.write("1");
            QDir(srcDir).removeRecursively();
        }
    }
}

void Bridge::migrateLegacyCachedDrivers() {
    const QString legacyDirPath = g70::DefinitionFetcher::cachedDriversDir();
    QDir legacyDir(legacyDirPath);
    if (!legacyDir.exists()) return;

    const QString destDirPath = g70::DefinitionFetcher::installedDriversDir();
    const QString prefix = QStringLiteral("lk-driver-");
    const QFileInfoList entries = legacyDir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo &fi : entries) {
        const QString name = fi.fileName();
        if (name == QLatin1String("drivers.json")) {
            const QString newManifest = g70::DefinitionFetcher::cacheRoot() + QStringLiteral("/drivers.json");
            if (!QFileInfo::exists(newManifest)) {
                QFile::rename(fi.absoluteFilePath(), newManifest);
            } else {
                QFile::remove(fi.absoluteFilePath());
            }
            continue;
        }
        if (!name.startsWith(prefix) || name.endsWith(QStringLiteral(".tmp"))) continue;

        QString backend = name.mid(prefix.size());
        if (backend.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
            backend.chop(4);
        }

        const QString dstPath = destDirPath + QLatin1Char('/') + name;
        if (QFileInfo::exists(dstPath)) {
            // Keep existing local driver in ~/.local/share/linux-keyboards/drivers/ and drop stale cache duplicate.
            // If a recorded approval hash belongs to the old cached copy and doesn't match the kept binary, clear it.
            if (g70::DefinitionFetcher::hasApprovedDriver(backend) &&
                !g70::DefinitionFetcher::verifyApprovedDriver(backend, dstPath)) {
                QSettings().remove(QStringLiteral("drivers/approvedSha256/") + backend);
            }
            QFile::remove(fi.absoluteFilePath());
            continue;
        }

        if (QFile::rename(fi.absoluteFilePath(), dstPath) ||
            (QFile::copy(fi.absoluteFilePath(), dstPath) && QFile::remove(fi.absoluteFilePath()))) {
            QFile::setPermissions(dstPath,
                QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                QFileDevice::ReadGroup | QFileDevice::ExeGroup |
                QFileDevice::ReadOther | QFileDevice::ExeOther);
        }
    }

    if (legacyDir.entryList(QDir::NoDotAndDotDot | QDir::AllEntries).isEmpty()) {
        legacyDir.rmdir(legacyDirPath);
    }
}

void Bridge::setProgress(const QString &message, double progress) {
    onMain(this, [this, message, progress] {
        busyMessage_ = message;
        busyProgress_ = progress;
        emit busyProgressChanged();
        emit statusChanged(message);
    });
}

void Bridge::setPresetDownload(bool active, double progress) {
    onMain(this, [this, active, progress] {
        presetDownloading_ = active;
        presetDownloadProgress_ = progress;
        emit presetDownloadChanged();
    });
}

void Bridge::setPendingDriver(const QVariantMap &info) {
    onMain(this, [this, info] {
        if (pendingDriver_ == info) return;
        pendingDriver_ = info;
        emit pendingDriverChanged();
    });
}

Bridge::~Bridge() {
    previewTimer_.stop();
    liveTravelTimer_.stop();
    {
        std::lock_guard<std::mutex> lk(mu_);
        stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

// --------------------------------------------------------------------------- settings
void Bridge::loadSettings() {
    QSettings s;
    forceGeneric_ = s.value(QStringLiteral("display/forceGeneric"), false).toBool();
    livePreviewEnabled_ = s.value(QStringLiteral("display/livePreview"), true).toBool();
    liveApply_ = s.value(QStringLiteral("general/liveApply"), true).toBool();
    restoreSession_ = s.value(QStringLiteral("general/restoreSession"), true).toBool();
    batteryPollSeconds_.store(std::clamp(s.value(QStringLiteral("general/batteryPollSeconds"), 15).toInt(), 5, 120));
    customPresetsDir_ = s.value(QStringLiteral("presets/customDir"), QString()).toString();
    const QString defaultRepoUrl = QStringLiteral("https://raw.githubusercontent.com/hireri/linux-keyboard-presets/main");
    const QString envRepoUrl = qEnvironmentVariable("LINUX_KEYBOARDS_PRESETS_URL").trimmed();
    presetsRepoUrl_ = s.value(QStringLiteral("presets/repoUrl"),
                              envRepoUrl.isEmpty() ? defaultRepoUrl : envRepoUrl).toString().trimmed();
    themeSync_ = g70::ThemeSyncConfig::load();
    systemPalette_ = g70::resolveSystemPalette();
}

void Bridge::updatePresetsWatcher() {
    const QStringList cur = presetsWatcher_.directories();
    if (!cur.isEmpty()) presetsWatcher_.removePaths(cur);
    const QString dir = keyboardsDir();
    QDir().mkpath(dir);
    presetsWatcher_.addPath(dir);
    const QString driversDir = g70::DefinitionFetcher::installedDriversDir();
    if (!driversDir.isEmpty() && driversDir != dir) {
        presetsWatcher_.addPath(driversDir);
    }
}

void Bridge::setLiveApply(bool v) {
    if (liveApply_ == v) return;
    liveApply_ = v;
    QSettings().setValue(QStringLiteral("general/liveApply"), v);
    emit settingsChanged();
}

void Bridge::setForceGeneric(bool v) {
    if (forceGeneric_ == v) return;
    forceGeneric_ = v;
    QSettings().setValue(QStringLiteral("display/forceGeneric"), v);
    emit settingsChanged();
    reloadPresets();
}

void Bridge::setLivePreviewEnabled(bool v) {
    if (livePreviewEnabled_ == v) return;
    livePreviewEnabled_ = v;
    QSettings().setValue(QStringLiteral("display/livePreview"), v);
    if (previewActive_ && livePreviewEnabled_ && !windowHidden_) {
        renderEffectFrame();
    }
    updatePreviewTimerState();
    emit settingsChanged();
}

void Bridge::setRestoreSession(bool v) {
    if (restoreSession_ == v) return;
    restoreSession_ = v;
    QSettings().setValue(QStringLiteral("general/restoreSession"), v);
    emit settingsChanged();
}

void Bridge::setBatteryPollSeconds(int secs) {
    secs = std::clamp(secs, 5, 120);
    if (batteryPollSeconds_.load() == secs) return;
    batteryPollSeconds_.store(secs);
    QSettings().setValue(QStringLiteral("general/batteryPollSeconds"), secs);
    emit settingsChanged();
}

void Bridge::updateThemeSyncWatcher() {
    const QStringList oldFiles = themeSyncWatcher_.files();
    if (!oldFiles.isEmpty()) themeSyncWatcher_.removePaths(oldFiles);
    const QStringList oldDirs = themeSyncWatcher_.directories();
    if (!oldDirs.isEmpty()) themeSyncWatcher_.removePaths(oldDirs);

    QSet<QString> dirs;
    for (const QString &filePath : systemPalette_.watchedFiles) {
        const QFileInfo fi(filePath);
        if (fi.exists()) themeSyncWatcher_.addPath(filePath);
        const QString parentDir = fi.absolutePath();
        if (QFileInfo::exists(parentDir)) dirs.insert(parentDir);
    }
    for (const QString &dir : dirs) {
        themeSyncWatcher_.addPath(dir);
    }
}

void Bridge::updateExternalStateWatcher() {
    const QString path = g70::externalLightingStatePath();
    const QFileInfo fi(path);
    const QString parentDir = fi.absolutePath();
    if (!parentDir.isEmpty()) {
        QDir().mkpath(parentDir);
        if (!externalStateWatcher_.directories().contains(parentDir)) {
            externalStateWatcher_.addPath(parentDir);
        }
    }
    if (fi.exists() && !externalStateWatcher_.files().contains(path)) {
        externalStateWatcher_.addPath(path);
    }
}

void Bridge::pollExternalLightingState() {
    updateExternalStateWatcher();
    if (!active_ || offlinePreview_) return;
    const QString path = g70::externalLightingStatePath();
    const QFileInfo fi(path);
    if (!fi.exists()) return;
    if (fi.lastModified().toMSecsSinceEpoch() <= lastExternalStateTs_) return;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) return;
    const QJsonObject obj = doc.object();
    const qint64 ts = obj.value(QStringLiteral("timestamp")).toVariant().toLongLong();
    if (ts <= lastExternalStateTs_) return;
    lastExternalStateTs_ = ts;

    const QString devId = obj.value(QStringLiteral("deviceId")).toString();
    if (!devId.isEmpty() && devId != QString::fromStdString(info_.id)) return;

    const QString mode = obj.value(QStringLiteral("mode")).toString();
    QVariantMap uiState;
    uiState[QStringLiteral("mode")] = mode;
    if (obj.contains(QStringLiteral("brightness"))) {
        uiState[QStringLiteral("brightness")] = obj.value(QStringLiteral("brightness")).toInt();
    }

    if (mode == QLatin1String("perkey")) {
        const QJsonArray arr = obj.value(QStringLiteral("colors")).toArray();
        if (size_t(arr.size()) == keyColors_.size()) {
            snapshotPrev();
            for (int i = 0; i < arr.size(); ++i) {
                g70::Rgb rgb{0, 0, 0};
                if (fromHex(arr[i].toString(), rgb)) {
                    keyColors_[size_t(i)] = rgb;
                }
            }
            rebuildLut();
            emit colorsReset(colors());
        }
        emit externalUiStateChanged(uiState);
    } else if (mode == QLatin1String("effects")) {
        if (obj.contains(QStringLiteral("effectId"))) {
            uiState[QStringLiteral("effectId")] = obj.value(QStringLiteral("effectId")).toInt();
        }
        if (obj.contains(QStringLiteral("effectColor"))) {
            uiState[QStringLiteral("effectColor")] = obj.value(QStringLiteral("effectColor")).toString();
        }
        if (obj.contains(QStringLiteral("speed"))) {
            uiState[QStringLiteral("speed")] = obj.value(QStringLiteral("speed")).toInt();
        }
        if (obj.contains(QStringLiteral("direction"))) {
            uiState[QStringLiteral("direction")] = obj.value(QStringLiteral("direction")).toInt();
        }
        if (obj.contains(QStringLiteral("colorful"))) {
            uiState[QStringLiteral("colorful")] = obj.value(QStringLiteral("colorful")).toBool();
        }
        emit externalUiStateChanged(uiState);
    }
}

void Bridge::onSystemThemeFilesChanged() {
    const QString prevAccent = systemPalette_.accent.name();
    const QString prevSecondary = g70::toHexString(g70::deriveSecondaryColor(systemPalette_));
    const QString prevSource = systemPalette_.source;
    const g70::SystemPalette next = g70::resolveSystemPalette();

    // Ignore transient fallback to "default" while a theme generator is mid-write.
    if (!prevSource.isEmpty() && prevSource != QLatin1String("default")
        && next.source == QLatin1String("default")) {
        updateThemeSyncWatcher();
        return;
    }

    systemPalette_ = next;
    updateThemeSyncWatcher();

    const QString nextSecondary = g70::toHexString(g70::deriveSecondaryColor(systemPalette_));
    const bool changed = (systemPalette_.accent.name() != prevAccent
                          || nextSecondary != prevSecondary
                          || systemPalette_.source != prevSource);
    if (changed) {
        emit systemPaletteChanged();
        if (themeSync_.enabled && active_ && !offlinePreview_) {
            syncWithSystemTheme();
        }
    }
}

void Bridge::setThemeSyncEnabled(bool v) {
    if (themeSync_.enabled == v) return;
    themeSync_.enabled = v;
    themeSync_.save();
    emit settingsChanged();
    if (v && active_ && !offlinePreview_) {
        syncWithSystemTheme();
    }
}

void Bridge::setThemeSyncStyle(const QString &style) {
    const QString normalized = style.trimmed().toLower();
    if (normalized != QLatin1String("solid")
        && normalized != QLatin1String("two-tone")
        && normalized != QLatin1String("effect")) {
        return;
    }
    if (themeSync_.style == normalized) return;
    themeSync_.style = normalized;
    themeSync_.save();
    emit settingsChanged();
    if (themeSync_.enabled && active_ && !offlinePreview_) {
        syncWithSystemTheme();
    }
}

void Bridge::setThemeSyncBrightness(int b) {
    b = std::clamp(b, 0, 5);
    if (themeSync_.brightness == b) return;
    themeSync_.brightness = b;
    themeSync_.save();
    emit settingsChanged();
    if (themeSync_.enabled && active_ && !offlinePreview_) {
        syncWithSystemTheme();
    }
}

void Bridge::setCustomPresetsDir(const QString &dir) {
    const QString cleaned = dir.trimmed();
    if (customPresetsDir_ == cleaned) return;
    customPresetsDir_ = cleaned;
    QSettings().setValue(QStringLiteral("presets/customDir"), cleaned);
    updatePresetsWatcher();
    emit settingsChanged();
    emit presetsFolderChanged();
    reloadPresets();
}

void Bridge::setPresetsRepoUrl(const QString &url) {
    const QString cleaned = url.trimmed();
    if (presetsRepoUrl_ == cleaned) return;
    presetsRepoUrl_ = cleaned;
    QSettings().setValue(QStringLiteral("presets/repoUrl"), cleaned);
    emit settingsChanged();
}

void Bridge::fetchOnlineDefinitions(bool forceRefresh) {
    const QString repoUrl = presetsRepoUrl_;
    const QString destRoot = keyboardsDir();
    submit(QStringLiteral("fetch_online"), [this, repoUrl, destRoot, forceRefresh]() -> QString {
        setProgress(QStringLiteral("Scanning USB devices…"), -1.0);
        hid_init();
        hid_device_info *head = hid_enumerate(0, 0);
        std::set<std::pair<uint16_t, uint16_t>> seen;
        std::set<std::pair<uint16_t, uint16_t>> viaCandidates;
        for (hid_device_info *p = head; p; p = p->next) {
            if (p->vendor_id == 0 && p->product_id == 0) continue;
            seen.insert({p->vendor_id, p->product_id});
            if (p->usage_page == 0xFF60 && p->usage == 0x0061) {
                viaCandidates.insert({p->vendor_id, p->product_id});
            }
        }
        if (head) hid_free_enumeration(head);

        // Refresh index.json once upfront so per-device preset lookups make zero 404 requests.
        if (!repoUrl.isEmpty()) {
            setProgress(QStringLiteral("Checking online preset index…"), -1.0);
            g70::DefinitionFetcher::fetchRemoteIndex(repoUrl, forceRefresh);
        }
        {
            std::lock_guard<std::mutex> lk(mu_);
            dismissedDrivers_.clear();
            promptedDrivers_.clear();
        }

        const int totalSteps = int(viaCandidates.size() + seen.size());
        int completedSteps = 0;
        int fetchedVia = 0;
        int fetchedPresets = 0;
        for (const auto &vp : viaCandidates) {
            if (totalSteps > 0) {
                setProgress(QStringLiteral("Checking VIA definitions…"),
                            double(completedSteps) / double(totalSteps));
            }
            if (!g70::DefinitionFetcher::fetchViaDefinition(vp.first, vp.second, forceRefresh).isEmpty()) {
                ++fetchedVia;
            }
            ++completedSteps;
        }
        for (const auto &vp : seen) {
            if (totalSteps > 0) {
                setProgress(QStringLiteral("Checking online presets…"),
                            double(completedSteps) / double(totalSteps));
            }
            const QString id = deviceIdHex(vp.first, vp.second);
            if (!repoUrl.isEmpty() &&
                !g70::DefinitionFetcher::fetchRemotePreset(id.toStdString(), repoUrl, forceRefresh, destRoot).isEmpty()) {
                ++fetchedPresets;
            }
            ++completedSteps;
        }

        setProgress(QStringLiteral("Checking compatible drivers…"), 1.0);
        onMain(this, [this] {
            emit presetsFolderChanged();
            reloadPresets();
            refresh(true);
        });

        if (fetchedVia == 0 && fetchedPresets == 0) {
            return QStringLiteral("No new online presets found for plugged-in USB devices");
        }
        return QStringLiteral("Downloaded %1 VIA definition(s) and %2 preset(s)")
            .arg(fetchedVia).arg(fetchedPresets);
    });
}

void Bridge::approveDriverInstall(const QString &backend) {
    const std::string key = backend.trimmed().toLower().toStdString();
    if (key.empty()) return;
    const QString qBackend = QString::fromStdString(key);
    const QString repoUrl = presetsRepoUrl_;
    const QString customDir = customPresetsDir_;
    const QString destRoot = keyboardsDir();

    driverInstalling_ = true;
    driverInstallError_.clear();
    cancelDriverDownload_.store(false);
    emit driverInstallStateChanged();

    submit(QStringLiteral("install_driver"), [this, key, qBackend, repoUrl, customDir, destRoot]() -> QString {
        setProgress(QStringLiteral("Fetching driver metadata…"), -1.0);
        g70::DriverReleaseInfo info;
        {
            std::lock_guard<std::mutex> lk(mu_);
            auto it = pendingDrivers_.find(key);
            if (it != pendingDrivers_.end()) info = it->second;
        }
        if (!info.valid()) {
            info = g70::DefinitionFetcher::fetchDriverInfo(qBackend, repoUrl, true);
        }

        const qint64 expectedSize = info.size;
        setProgress(QStringLiteral("Downloading lk-driver-%1…").arg(qBackend), 0.0);
        QString err;
        const QString installed = g70::DefinitionFetcher::downloadDriverBinary(
            info, &err,
            [this, qBackend, expectedSize](qint64 received, qint64 total) {
                const qint64 denom = total > 0 ? total : expectedSize;
                if (denom > 0) {
                    const double ratio = std::clamp(double(received) / double(denom), 0.0, 1.0);
                    const int pct = int(std::round(ratio * 100.0));
                    setProgress(QStringLiteral("Downloading lk-driver-%1… (%2%)").arg(qBackend).arg(pct), ratio);
                } else {
                    setProgress(QStringLiteral("Downloading lk-driver-%1…").arg(qBackend), -1.0);
                }
            },
            &cancelDriverDownload_);
        if (installed.isEmpty()) {
            const bool cancelled = cancelDriverDownload_.load();
            const QString msg = err.isEmpty() ? QStringLiteral("Driver download failed") : err;
            onMain(this, [this, cancelled, msg] {
                driverInstalling_ = false;
                driverInstallError_ = cancelled ? QString() : msg;
                emit driverInstallStateChanged();
            });
            if (cancelled) return QStringLiteral("Driver download cancelled");
            throw g70::DeviceError(msg.toStdString());
        }

        setProgress(QStringLiteral("Verifying SHA-256 checksum…"), 1.0);
        if (!repoUrl.isEmpty()) {
            const auto candidates = g70::discoverBackendCandidates(customDir, repoUrl);
            for (const auto &cand : candidates) {
                if (cand.backend == key && cand.presetDir.isEmpty()) {
                    setProgress(QStringLiteral("Downloading preset for %1…").arg(cand.boardName), -1.0);
                    g70::DefinitionFetcher::fetchRemotePreset(cand.deviceId, repoUrl, false, destRoot);
                }
            }
        }
        setProgress(QStringLiteral("Connecting…"), 1.0);
        {
            std::lock_guard<std::mutex> lk(mu_);
            dismissedDrivers_.erase(key);
            promptedDrivers_.erase(key);
            pendingDrivers_.erase(key);
        }
        setPendingDriver({});
        onMain(this, [this] {
            driverInstalling_ = false;
            driverInstallError_.clear();
            emit driverInstallStateChanged();
            emit presetsFolderChanged();
            refresh(false);
        });
        return QStringLiteral("Installed & verified driver %1").arg(qBackend);
    });
}

void Bridge::cancelDriverInstall() {
    cancelDriverDownload_.store(true);
}

void Bridge::dismissDriverInstall(const QString &backend) {
    const std::string key = backend.trimmed().toLower().toStdString();
    std::lock_guard<std::mutex> lk(mu_);
    dismissedDrivers_.insert(key);
}

void Bridge::reopenDriverPrompt() {
    if (pendingDriver_.isEmpty()) {
        refresh(true);
        return;
    }
    driverInstallError_.clear();
    emit driverInstallStateChanged();
    emit driverInstallPrompt(
        pendingDriver_.value(QStringLiteral("backend")).toString(),
        pendingDriver_.value(QStringLiteral("boardName")).toString(),
        pendingDriver_.value(QStringLiteral("deviceId")).toString(),
        pendingDriver_.value(QStringLiteral("sha256")).toString(),
        pendingDriver_.value(QStringLiteral("sizeBytes")).toLongLong(),
        pendingDriver_.value(QStringLiteral("previewImageUrl")).toString());
}

void Bridge::reloadPresets() {
    if (!active_) return;
    artPack_ = g70::ArtPack::resolve(info_.id, forceGeneric_, customPresetsDir_);
    ++artVersion_;

    const auto &L = active_->layout();
    const auto [maxX, maxY] = layoutExtent(L);
    keyRects_.clear();
    keyRects_.reserve(L.size());
    for (const auto &k : L) {
        keyRects_.push_back(keyRectFor(artPack_, k, maxX, maxY));
    }
    rebuildLut();
    emit deviceChanged();
}

void Bridge::openPresetsFolder() const {
    const QString dir = keyboardsDir();
    QDir().mkpath(dir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

// --------------------------------------------------------------------------- device activation
void Bridge::activateBackend(g70::KeyboardBackend *backend, bool offline) {
    active_ = backend;
    offlinePreview_ = offline;
    offlineCustomPreset_ = false;
    offlineLayout_.clear();
    info_ = active_->info();
    if (offline) info_.transport = "none";
    artPack_ = g70::ArtPack::resolve(info_.id, forceGeneric_, customPresetsDir_);
    ++artVersion_;

    // On-the-fly preset fetch: if a real keyboard connects without a local art pack,
    // check index.json and download only this keyboard's preset in the background into keyboardsDir().
    if (!offline && !info_.id.empty() && !artPack_.valid && !presetsRepoUrl_.isEmpty()) {
        const std::string devId = info_.id;
        const QString repoUrl = presetsRepoUrl_;
        const QString destRoot = keyboardsDir();
        submit(QStringLiteral("auto_fetch_preset"), [this, devId, repoUrl, destRoot]() -> QString {
            setPresetDownload(true, -1.0);
            const QString dir = g70::DefinitionFetcher::fetchRemotePreset(
                devId, repoUrl, false, destRoot,
                [this](qint64 done, qint64 total) {
                    const double ratio = total > 0 ? std::clamp(double(done) / double(total), 0.0, 1.0) : -1.0;
                    setPresetDownload(true, ratio);
                });
            setPresetDownload(false, -1.0);
            if (dir.isEmpty()) return {};
            onMain(this, [this, devId] {
                emit presetsFolderChanged();
                if (active_ && info_.id == devId) {
                    reloadPresets();
                }
            });
            return QStringLiteral("Downloaded online preset for %1").arg(QString::fromStdString(devId));
        });
    }

    const auto &L = active_->layout();
    const auto [maxX, maxY] = layoutExtent(L);

    keySlots_.clear();
    keyPos_.clear();
    keyRects_.clear();
    keySlots_.reserve(L.size());
    keyPos_.reserve(L.size());
    keyRects_.reserve(L.size());

    for (const auto &k : L) {
        keySlots_.push_back(k.slot);
        keyPos_.push_back({k.slot, clamp01((k.x + k.w * 0.5) / maxX), clamp01((k.y + k.h * 0.5) / maxY)});
        keyRects_.push_back(keyRectFor(artPack_, k, maxX, maxY));
    }

    keyColors_ = active_->defaultPerKeyColors();

    // Initialize Hall-Effect & Device state aligned with layout()
    actuation_.assign(L.size(), g70::KeyActuation{});
    socdPairs_.clear();
    liveTravel_.clear();
    liveTravel_.reserve(int(L.size()));
    for (size_t i = 0; i < L.size(); ++i) liveTravel_ << 0.0;
    if (liveTravelActive_) setLiveTravelActive(false);
    pollingRate_ = info_.caps.pollingRates.empty() ? 1000 : info_.caps.pollingRates.back();
    activeProfileSlot_ = 0;
    winLock_ = false;
    macMode_ = false;

    // Restore last saved per-key colors if session persistence is enabled
    if (restoreSession_) {
        const QVariantMap sess = loadSessionState();
        const QVariantList savedCols = sess.value(QStringLiteral("colors")).toList();
        if (size_t(savedCols.size()) == keyColors_.size()) {
            for (size_t i = 0; i < keyColors_.size(); ++i) {
                g70::Rgb c;
                if (fromHex(savedCols[int(i)].toString(), c)) keyColors_[i] = c;
            }
        }
    }

    clearUndoHistory();
    refreshProfileList();

    rebuildLut();
    lutPrev_ = lut_;
    lightmapPrev_ = lightmap_;
    previewLut_ = QImage(g70::kSlots, 1, QImage::Format_RGBA8888);
    previewLut_.fill(Qt::black);
    previewLightmap_ = g70::buildBlurredLightmap(previewLut_, keySlots_, keyRects_);
    previewColors_ = QStringList(int(L.size()), QStringLiteral("#000000"));

    emit deviceChanged();
    emit colorsReset(colors());
    emit actuationChanged();
    emit liveTravelChanged();
    emit deviceSettingsChanged();
    updatePreviewTimerState();

    if (!offline && (info_.caps.hasActuation || info_.caps.hasPollingRate || info_.caps.hasSocd)) {
        if (info_.caps.hasActuation) readActuation();
        if (info_.caps.hasPollingRate || info_.caps.hasSocd || info_.caps.profileCount > 0) {
            readDeviceSettings();
        }
    }
    if (!offline && info_.caps.hasLightBar) {
        readLightBar();
    }
    if (!offline && themeSync_.enabled && (info_.caps.hasPerKeyRgb || info_.caps.hasEffects)) {
        syncWithSystemTheme();
    } else if (!offline && info_.caps.hasReadBack && info_.caps.hasPerKeyRgb) {
        auto *dev = active_;
        submit(QStringLiteral("auto_read_keys"), [this, dev]() -> QString {
            if (!dev) return {};
            try {
                const auto cols = dev->readPerKey();
                if (cols.empty()) return {};
                onMain(this, [this, cols] {
                    if (cols.size() != keyColors_.size()) return;
                    keyColors_ = cols;
                    clearUndoHistory();
                    rebuildLut();
                    lutPrev_ = lut_;
                    lightmapPrev_ = lightmap_;
                    emit colorsReset(colors());
                });
            } catch (...) {
                // Silent fallback to session/default colors if readback is unavailable.
            }
            return {};
        });
    }
}

void Bridge::clearBackend() {
    active_ = nullptr;
    offlinePreview_ = false;
    offlineCustomPreset_ = false;
    offlineLayout_.clear();
    info_ = {};
    artPack_ = {};
    keyColors_.clear();
    keySlots_.clear();
    keyPos_.clear();
    keyRects_.clear();
    profileNames_.clear();
    activeProfile_.clear();
    actuation_.clear();
    socdPairs_.clear();
    liveTravel_.clear();
    if (liveTravelActive_) setLiveTravelActive(false);
    clearUndoHistory();
    updatePreviewTimerState();
    emit profilesChanged();
    emit deviceChanged();
    emit colorsReset({});
    emit actuationChanged();
    emit liveTravelChanged();
    emit deviceSettingsChanged();
}

void Bridge::openOfflineDevice(const QString &backendId) {
    if (backendId == QLatin1String("via")) {
        activateBackend(via_.get(), true);
        emit transportChanged(QStringLiteral("none"), -1);
    } else if (backendId == QLatin1String("bytetech_he")) {
        openOfflinePreset(QStringLiteral("372e_103e"));
    } else {
        openOfflinePreset(QStringLiteral("05ac_024f"));
    }
}

void Bridge::openOfflinePreset(const QString &deviceId) {
    const QString id = deviceId.trimmed().toLower();
    if (id.isEmpty()) {
        openOfflineDevice(QStringLiteral("via"));
        return;
    }

    g70::BoardPreset preset;
    const bool hasPreset = g70::PresetLoader::loadById(id.toStdString(), preset, customPresetsDir_);
    auto pack = g70::ArtPack::resolve(id.toStdString(), false, customPresetsDir_);

    active_ = via_.get();
    offlinePreview_ = true;
    offlineCustomPreset_ = true;
    info_ = {};
    info_.id = id.toStdString();
    info_.name = !pack.manifestName.isEmpty() ? pack.manifestName.toStdString()
               : (hasPreset && !preset.name.empty() ? preset.name : id.toStdString());
    const QStringList parts = id.split(QLatin1Char('_'));
    if (parts.size() == 2) {
        info_.vid = uint16_t(parts[0].toUInt(nullptr, 16));
        info_.pid = uint16_t(parts[1].toUInt(nullptr, 16));
    }
    info_.backend = (hasPreset && !preset.backend.empty()) ? preset.backend : "via";
    info_.transport = "none";
    if (hasPreset) {
        info_.caps = preset.caps;
        if (!info_.caps.hasPerKeyRgb && !info_.caps.hasEffects && !info_.caps.hasActuation) {
            info_.caps.hasPerKeyRgb = true;
            info_.caps.hasEffects = true;
        }
    } else {
        info_.caps.hasPerKeyRgb = true;
        info_.caps.hasEffects = true;
    }
    info_.caps.hasReadBack = false;
    info_.caps.hasBattery = false;
    artPack_ = std::move(pack);
    ++artVersion_;

    keySlots_.clear();
    keyPos_.clear();
    keyRects_.clear();
    keyColors_.clear();
    offlineLayout_.clear();

    if (hasPreset && !preset.layout.empty()) {
        offlineLayout_ = preset.layout;
        const auto [maxX, maxY] = layoutExtent(offlineLayout_);
        for (const auto &k : offlineLayout_) {
            keySlots_.push_back(k.slot);
            keyPos_.push_back({k.slot, clamp01((k.x + k.w * 0.5) / maxX), clamp01((k.y + k.h * 0.5) / maxY)});
            keyRects_.push_back(keyRectFor(artPack_, k, maxX, maxY));
            keyColors_.push_back({10, 132, 255});
        }
    } else {
        std::vector<int> sortedSlots;
        sortedSlots.reserve(artPack_.keyRects.size());
        for (const auto &kv : artPack_.keyRects) sortedSlots.push_back(kv.first);
        std::sort(sortedSlots.begin(), sortedSlots.end());

        for (int sl : sortedSlots) {
            const auto &rc = artPack_.keyRects.at(sl);
            keySlots_.push_back(sl);
            keyPos_.push_back({sl, clamp01(rc[0] + rc[2] * 0.5), clamp01(rc[1] + rc[3] * 0.5)});
            keyRects_.push_back(rc);
            keyColors_.push_back({10, 132, 255});
            g70::KeySpec ks;
            ks.label = "K" + std::to_string(sl);
            ks.slot = sl;
            ks.x = rc[0] * 16.0;
            ks.y = rc[1] * 6.0;
            ks.w = std::max(0.5, rc[2] * 16.0);
            ks.h = std::max(0.5, rc[3] * 6.0);
            offlineLayout_.push_back(std::move(ks));
        }
    }

    actuation_.assign(keySlots_.size(), g70::KeyActuation{});
    liveTravel_.clear();
    for (size_t i = 0; i < keySlots_.size(); ++i) liveTravel_.append(0.0);
    socdPairs_.clear();

    clearUndoHistory();
    refreshProfileList();
    rebuildLut();
    lutPrev_ = lut_;
    lightmapPrev_ = lightmap_;
    previewLut_ = QImage(g70::kSlots, 1, QImage::Format_RGBA8888);
    previewLut_.fill(Qt::black);
    previewLightmap_ = g70::buildBlurredLightmap(previewLut_, keySlots_, keyRects_);
    previewColors_ = QStringList(int(keySlots_.size()), QStringLiteral("#000000"));

    emit deviceChanged();
    emit colorsReset(colors());
    emit actuationChanged();
    emit liveTravelChanged();
    emit deviceSettingsChanged();
    emit transportChanged(QStringLiteral("none"), -1);
    updatePreviewTimerState();
}

void Bridge::closeOfflineDevice() {
    if (offlinePreview_) {
        clearBackend();
        emit transportChanged(QStringLiteral("none"), -1);
    }
}

// --------------------------------------------------------------------------- Preset Lab helpers
QString Bridge::urlToLocalPath(const QString &urlOrPath) const {
    return g70::PresetLabService::urlToLocalPath(urlOrPath);
}

void Bridge::copyToClipboard(const QString &text) const {
    if (auto *cb = QGuiApplication::clipboard()) {
        cb->setText(text);
    }
}

void Bridge::openPath(const QString &pathOrUrl) const {
    const QString s = pathOrUrl.trimmed();
    if (s.startsWith(QStringLiteral("http://")) || s.startsWith(QStringLiteral("https://"))) {
        QDesktopServices::openUrl(QUrl(s));
    } else {
        QDesktopServices::openUrl(QUrl::fromLocalFile(urlToLocalPath(s)));
    }
}

QVariantMap Bridge::scanSourceFolder(const QString &folderUrlOrPath) const {
    return g70::PresetLabService::scanSourceFolder(folderUrlOrPath);
}

QVariantMap Bridge::parseViaJson(const QString &fileUrlOrPath) const {
    return g70::PresetLabService::parseViaJson(fileUrlOrPath);
}

QVariantList Bridge::installedPresets() const {
    return g70::PresetLabService::installedPresets(keyboardsDir());
}

QVariantList Bridge::installedDrivers() const {
    return g70::PresetLabService::installedDrivers();
}

bool Bridge::removeLocalPresetOverride(const QString &deviceId) {
    const QString id = deviceId.trimmed().toLower();
    if (id.isEmpty() || id.contains(QLatin1Char('/')) || id.contains(QStringLiteral(".."))) return false;

    bool removed = false;
    QDir localTarget(keyboardsDir() + QLatin1Char('/') + id);
    if (localTarget.exists()) {
        removed = localTarget.removeRecursively();
    } else {
        QDir cachedTarget(g70::DefinitionFetcher::cachedPresetsDir() + QLatin1Char('/') + id);
        if (cachedTarget.exists()) {
            removed = cachedTarget.removeRecursively();
        }
        QFile::remove(g70::DefinitionFetcher::cachedPresetsDir() + QLatin1Char('/') + id + QStringLiteral(".miss"));
    }

    if (removed) {
        reloadPresets();
        onMain(this, [this] { emit presetsFolderChanged(); });
    }
    return removed;
}

bool Bridge::removeDriver(const QString &backend) {
    const QString key = backend.trimmed().toLower();
    if (key.isEmpty() || key.contains(QLatin1Char('/')) || key.contains(QStringLiteral(".."))) return false;

    const std::string stdKey = key.toStdString();
#ifdef _WIN32
    const QString fileName = QStringLiteral("/lk-driver-") + key + QStringLiteral(".exe");
#else
    const QString fileName = QStringLiteral("/lk-driver-") + key;
#endif
    const QString installedPath = g70::DefinitionFetcher::installedDriversDir() + fileName;
    const QString legacyPath = g70::DefinitionFetcher::cachedDriversDir() + fileName;
    const bool hasInstalled = QFileInfo::exists(installedPath);
    const bool hasLegacy = QFileInfo::exists(legacyPath);
    if (!hasInstalled && !hasLegacy) return false;

    if (active_ && info_.backend == stdKey && !offlinePreview_) {
        clearBackend();
    }

    bool removed = false;
    if (hasInstalled) removed = QFile::remove(installedPath) || removed;
    if (hasLegacy) removed = QFile::remove(legacyPath) || removed;
    if (!removed) return false;

    QSettings().remove(QStringLiteral("drivers/approvedSha256/") + key);

    submit(QStringLiteral("remove_driver"), [this, stdKey, key]() -> QString {
        if (lastFoundBackend_ && lastFoundInfo_.backend == stdKey) {
            lastFoundBackend_ = nullptr;
            lastFoundInfo_ = {};
        }
        lastPluggedHidIds_.clear();
        processBackends_.erase(stdKey);
        {
            std::lock_guard<std::mutex> lk(mu_);
            promptedDrivers_.erase(stdKey);
            dismissedDrivers_.erase(stdKey);
            pendingDrivers_.erase(stdKey);
        }
        onMain(this, [this] {
            emit presetsFolderChanged();
            refresh(false);
        });
        return QStringLiteral("Removed driver %1").arg(key);
    });
    onMain(this, [this] { emit presetsFolderChanged(); });
    return true;
}

void Bridge::openDriversFolder() const {
    const QString dir = g70::DefinitionFetcher::installedDriversDir();
    QDir().mkpath(dir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

void Bridge::compilePreset(const QVariantMap &spec) {
    presetLab_.compilePreset(spec, keyboardsDir());
}

QString Bridge::exportPresetForPr(const QString &deviceId,
                                  const QString &destFolderUrlOrPath,
                                  bool includeSource) const {
    return g70::PresetLabService::exportPresetForPr(deviceId, keyboardsDir(), destFolderUrlOrPath, includeSource);
}

// --------------------------------------------------------------------------- undo / redo
void Bridge::pushUndoSnapshot() {
    if (keyColors_.empty()) return;
    undoStack_.push_back(keyColors_);
    if (undoStack_.size() > 50) undoStack_.erase(undoStack_.begin());
    redoStack_.clear();
    emit undoChanged();
}

void Bridge::clearUndoHistory() {
    undoStack_.clear();
    redoStack_.clear();
    strokeArmed_ = false;
    emit undoChanged();
}

void Bridge::beginStroke() {
    strokeArmed_ = true;
}

void Bridge::undo() {
    if (undoStack_.empty()) return;
    redoStack_.push_back(keyColors_);
    snapshotPrev();
    keyColors_ = std::move(undoStack_.back());
    undoStack_.pop_back();
    rebuildLut();
    emit colorsReset(colors());
    emit undoChanged();
}

void Bridge::redo() {
    if (redoStack_.empty()) return;
    undoStack_.push_back(keyColors_);
    snapshotPrev();
    keyColors_ = std::move(redoStack_.back());
    redoStack_.pop_back();
    rebuildLut();
    emit colorsReset(colors());
    emit undoChanged();
}

// --------------------------------------------------------------------------- profiles & session
QJsonArray Bridge::colorHexArray() const {
    QJsonArray cols;
    for (const auto &c : keyColors_) cols.append(hexOf(c));
    return cols;
}

void Bridge::refreshProfileList() {
    profileNames_.clear();
    activeProfile_.clear();
    if (!active_ || info_.id.empty()) {
        emit profilesChanged();
        return;
    }
    profileNames_ = g70::ProfileStore::listProfiles(deviceId(), &activeProfile_);
    emit profilesChanged();
}

QVariantMap Bridge::loadSessionState() const {
    if (!active_ || info_.id.empty()) return {};
    return g70::ProfileStore::loadSession(deviceId());
}

void Bridge::saveSessionState(const QVariantMap &state) {
    if (!active_ || info_.id.empty() || !restoreSession_) return;
    g70::ProfileStore::saveSession(deviceId(), state, colorHexArray());
}

void Bridge::saveProfile(const QString &name, const QVariantMap &state) {
    const QString clean = name.trimmed();
    if (!active_ || info_.id.empty() || clean.isEmpty()) return;
    g70::ProfileStore::saveProfile(deviceId(), clean, state, colorHexArray());
    refreshProfileList();
    activeProfile_ = clean;
    emit profilesChanged();
}

QVariantMap Bridge::loadProfile(const QString &name) {
    if (!active_ || info_.id.empty()) return {};
    const QJsonObject entry = g70::ProfileStore::loadProfile(deviceId(), name);
    if (entry.isEmpty()) return {};

    const QJsonArray cols = entry.value(QStringLiteral("colors")).toArray();
    if (size_t(cols.size()) == keyColors_.size()) {
        pushUndoSnapshot();
        snapshotPrev();
        for (size_t i = 0; i < keyColors_.size(); ++i) {
            g70::Rgb c;
            if (fromHex(cols[int(i)].toString(), c)) keyColors_[i] = c;
        }
        rebuildLut();
        emit colorsReset(colors());
    }

    activeProfile_ = name;
    emit profilesChanged();
    return entry.toVariantMap();
}

void Bridge::deleteProfile(const QString &name) {
    if (!active_ || info_.id.empty() || name.isEmpty()) return;
    g70::ProfileStore::deleteProfile(deviceId(), name);
    refreshProfileList();
}

// --------------------------------------------------------------------------- device specs & diagnostics
QVariantList Bridge::deviceSpecs() const {
    QVariantList out;
    if (!active_) return out;

    auto addRow = [&](const QString &label, const QString &value) {
        if (value.isEmpty()) return;
        QVariantMap m;
        m.insert(QStringLiteral("label"), label);
        m.insert(QStringLiteral("value"), value);
        out << m;
    };

    char usbBuf[32];
    std::snprintf(usbBuf, sizeof usbBuf, "%04x:%04x", info_.vid, info_.pid);
    addRow(QStringLiteral("USB ID"), QString::fromLatin1(usbBuf));
    addRow(QStringLiteral("Backend"), QString::fromStdString(info_.backend));
    addRow(QStringLiteral("Connection"),
           offlinePreview_ ? QStringLiteral("Offline preview")
         : info_.transport == "wired" ? QStringLiteral("USB wired")
         : info_.transport == "dongle" ? QStringLiteral("2.4 GHz wireless dongle")
         : QStringLiteral("Disconnected"));
    addRow(QStringLiteral("Keys"), QString::number(offlineCustomPreset_ ? offlineLayout_.size() : active_->layout().size()));
    addRow(QStringLiteral("Renderer"),
           artPack_.valid ? QStringLiteral("Art pack (%1×%2)").arg(artPack_.width).arg(artPack_.height)
                          : QStringLiteral("Generic vector fallback"));

    // Optional technical specs from preset manifest.json
    for (const auto &kv : artPack_.specs) {
        addRow(kv.first, kv.second);
    }
    return out;
}

QVariantList Bridge::detectedHidDevices() const {
    QVariantList out;
    hid_init();
    hid_device_info *head = hid_enumerate(0, 0);
    QSet<QString> seen;
    for (hid_device_info *p = head; p; p = p->next) {
        // Show vendor-defined HID interfaces (usage page >= 0xFF00) relevant to keyboards
        if (p->usage_page < 0xFF00) continue;
        char keyBuf[48];
        std::snprintf(keyBuf, sizeof keyBuf, "%04x:%04x:%04x:%04x",
                      p->vendor_id, p->product_id, p->usage_page, p->usage);
        const QString key = QString::fromLatin1(keyBuf);
        if (seen.contains(key)) continue;
        seen.insert(key);

        QString prod;
        if (p->product_string) prod = QString::fromWCharArray(p->product_string);
        if (prod.isEmpty()) prod = QStringLiteral("HID Device");

        QVariantMap m;
        m.insert(QStringLiteral("name"), prod);
        m.insert(QStringLiteral("vidPid"), QStringLiteral("%1:%2")
                 .arg(p->vendor_id, 4, 16, QLatin1Char('0'))
                 .arg(p->product_id, 4, 16, QLatin1Char('0')));
        m.insert(QStringLiteral("usage"), QStringLiteral("0x%1:0x%2")
                 .arg(p->usage_page, 4, 16, QLatin1Char('0')).toUpper()
                 .arg(p->usage, 4, 16, QLatin1Char('0')).toUpper());
        out << m;
    }
    if (head) hid_free_enumeration(head);
    return out;
}

// --------------------------------------------------------------------------- state helpers
void Bridge::snapshotPrev() {
    lutPrev_ = lut_;
    lightmapPrev_ = lightmap_;
    ++lutPrevVersion_;
    emit lutPrevChanged();
}

void Bridge::rebuildLut() {
    lut_ = g70::buildSlotLut(keySlots_, keyColors_);
    lightmap_ = g70::buildBlurredLightmap(lut_, keySlots_, keyRects_);
    ++lutVersion_;
    emit lutChanged();
}

QVariantList Bridge::keyRects() const {
    QVariantList out;
    for (const auto &r : keyRects_) {
        QVariantList q;
        q << r[0] << r[1] << r[2] << r[3];
        out << QVariant(q);
    }
    return out;
}

QString Bridge::hexOf(g70::Rgb c) const {
    return QStringLiteral("#%1%2%3")
        .arg(c.r, 2, 16, QLatin1Char('0'))
        .arg(c.g, 2, 16, QLatin1Char('0'))
        .arg(c.b, 2, 16, QLatin1Char('0'));
}

bool Bridge::fromHex(const QString &hex, g70::Rgb &out) const {
    QString s = hex.trimmed();
    if (s.startsWith(QLatin1Char('#'))) s.remove(0, 1);
    if (s.size() == 3) {
        const QChar a = s[0], b = s[1], c = s[2];
        s = QString() + a + a + b + b + c + c;
    }
    if (s.size() != 6) return false;
    bool ok = false;
    uint v = s.toUInt(&ok, 16);
    if (!ok) return false;
    out = {uint8_t((v >> 16) & 0xFF), uint8_t((v >> 8) & 0xFF), uint8_t(v & 0xFF)};
    return true;
}

QStringList Bridge::colors() const {
    QStringList out;
    out.reserve(int(keyColors_.size()));
    for (const auto &c : keyColors_) out << hexOf(c);
    return out;
}

QVariantList Bridge::layout() const {
    QVariantList out;
    if (!active_) return out;
    const auto &L = offlineCustomPreset_ ? offlineLayout_ : active_->layout();
    for (const auto &k : L) {
        QVariantMap m;
        m.insert(QStringLiteral("label"), QString::fromStdString(k.label));
        m.insert(QStringLiteral("slot"), k.slot);
        m.insert(QStringLiteral("row"), k.row);
        m.insert(QStringLiteral("col"), k.col);
        m.insert(QStringLiteral("x"), k.x);
        m.insert(QStringLiteral("y"), k.y);
        m.insert(QStringLiteral("w"), k.w);
        m.insert(QStringLiteral("h"), k.h);
        out << m;
    }
    return out;
}

QVariantList Bridge::effects() const {
    QVariantList out;
    if (!active_) return out;
    for (const auto &e : active_->effects()) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), e.id);
        m.insert(QStringLiteral("name"), QString::fromStdString(e.name));
        m.insert(QStringLiteral("isOff"), e.isOff);
        m.insert(QStringLiteral("alwaysRainbow"), e.alwaysRainbow);
        m.insert(QStringLiteral("usesSpeed"), e.usesSpeed);
        m.insert(QStringLiteral("usesDirection"), e.usesDirection);
        m.insert(QStringLiteral("isReactive"), e.isReactive);
        m.insert(QStringLiteral("hasPreview"), e.preview != g70::PreviewKind::None);
        out << m;
    }
    return out;
}

QVariantList Bridge::lightBarEffects() const {
    QVariantList out;
    if (!active_ || !info_.caps.hasLightBar) return out;
    const auto &list = active_->lightBarEffects();
    if (!list.empty()) {
        for (const auto &e : list) {
            QVariantMap m;
            m.insert(QStringLiteral("id"), e.id);
            m.insert(QStringLiteral("name"), QString::fromStdString(e.name));
            m.insert(QStringLiteral("isOff"), e.isOff);
            m.insert(QStringLiteral("alwaysRainbow"), e.alwaysRainbow);
            m.insert(QStringLiteral("usesSpeed"), e.usesSpeed);
            m.insert(QStringLiteral("usesDirection"), e.usesDirection);
            m.insert(QStringLiteral("isReactive"), e.isReactive);
            m.insert(QStringLiteral("hasPreview"), false);
            out << m;
        }
        return out;
    }
    if (offlinePreview_) {
        struct FallbackEff { int id; const char *name; bool isOff, rainbow, spd; };
        static const FallbackEff kFallback[] = {
            {0, "Off",            true,  false, false},
            {1, "Flowing Stream", false, false, true},
            {2, "Color Cycle",    false, true,  true},
            {3, "Static",         false, false, false},
            {4, "Breathing",      false, false, true},
            {5, "Bounce",         false, false, true},
        };
        for (const auto &e : kFallback) {
            QVariantMap m;
            m.insert(QStringLiteral("id"), e.id);
            m.insert(QStringLiteral("name"), QString::fromLatin1(e.name));
            m.insert(QStringLiteral("isOff"), e.isOff);
            m.insert(QStringLiteral("alwaysRainbow"), e.rainbow);
            m.insert(QStringLiteral("usesSpeed"), e.spd);
            m.insert(QStringLiteral("usesDirection"), false);
            m.insert(QStringLiteral("isReactive"), false);
            m.insert(QStringLiteral("hasPreview"), false);
            out << m;
        }
    }
    return out;
}

QVariantList Bridge::commonKeycodes() const {
    QVariantList out;
    for (const auto &kv : g70::ViaBackend::commonKeycodes()) {
        QVariantMap m;
        m.insert(QStringLiteral("code"), int(kv.first));
        m.insert(QStringLiteral("label"), QString::fromStdString(kv.second));
        out << m;
    }
    return out;
}

QStringList Bridge::presetsSearchRoots() const {
    QStringList roots;
    roots << g70::ArtPack::keyboardsDir(customPresetsDir_);
    roots << g70::DefinitionFetcher::cachedPresetsDir();
    return roots;
}

g70::KeyboardBackend *Bridge::probeAnyBackend() {
    const auto candidates = g70::discoverBackendCandidates(customPresetsDir_, presetsRepoUrl_);
    const QStringList roots = presetsSearchRoots();
    QVariantMap detectedPendingDriver;
    std::set<std::string> probedKeys;

    for (const auto &cand : candidates) {
        const std::string &backend = cand.backend;
        const std::string &id = cand.deviceId;
        const QString &boardName = cand.boardName;
        const QString &presetDir = cand.presetDir;
        const QString &previewImageUrl = cand.previewImageUrl;

        // If the external driver binary is available locally, run/probe it
        if (!g70::ProcessBackend::findDriverBinary(backend).isEmpty()) {
            QString resolvedPresetDir = presetDir;
            // Preset-driven backends (e.g. bytetech_he) need manifest.json/layout.json
            // on disk before their driver can match the device in probe().
            if (resolvedPresetDir.isEmpty() && !presetsRepoUrl_.isEmpty()) {
                resolvedPresetDir = g70::DefinitionFetcher::fetchRemotePreset(
                    id, presetsRepoUrl_, false, keyboardsDir());
                if (!resolvedPresetDir.isEmpty()) {
                    onMain(this, [this] { emit presetsFolderChanged(); });
                }
            }

            const std::string probeKey = backend + "|" + resolvedPresetDir.toStdString();
            if (!probedKeys.insert(probeKey).second) continue;

            auto &slot = processBackends_[backend];
            if (!slot) slot = std::make_unique<g70::ProcessBackend>(backend);
            slot->setPresetsContext(resolvedPresetDir, roots);
            if (slot->probe()) {
                setPendingDriver({});
                return slot.get();
            }
            continue;
        }

        // Driver is not installed yet: fetch release metadata so empty state & prompt can offer it
        if (!presetsRepoUrl_.isEmpty()) {
            const auto drvInfo = g70::DefinitionFetcher::fetchDriverInfo(
                QString::fromStdString(backend), presetsRepoUrl_, false);
            if (drvInfo.valid()) {
                const QString qBackend = QString::fromStdString(backend);
                const QString qId = QString::fromStdString(id);
                if (detectedPendingDriver.isEmpty()) {
                    detectedPendingDriver[QStringLiteral("backend")] = qBackend;
                    detectedPendingDriver[QStringLiteral("boardName")] = boardName;
                    detectedPendingDriver[QStringLiteral("deviceId")] = qId;
                    detectedPendingDriver[QStringLiteral("sha256")] = drvInfo.sha256;
                    detectedPendingDriver[QStringLiteral("sizeBytes")] = drvInfo.size;
                    detectedPendingDriver[QStringLiteral("previewImageUrl")] = previewImageUrl;
                }

                bool shouldPrompt = false;
                {
                    std::lock_guard<std::mutex> lk(mu_);
                    pendingDrivers_[backend] = drvInfo;
                    if (!dismissedDrivers_.count(backend) && !promptedDrivers_.count(backend)) {
                        promptedDrivers_.insert(backend);
                        shouldPrompt = true;
                    }
                }
                if (shouldPrompt) {
                    onMain(this, [this, qBackend, boardName, qId, drvInfo, previewImageUrl] {
                        emit driverInstallPrompt(qBackend, boardName, qId, drvInfo.sha256, drvInfo.size, previewImageUrl);
                    });
                }
            }
        }
    }

    if (via_->probe()) {
        setPendingDriver({});
        return via_.get();
    }
    setPendingDriver(detectedPendingDriver);
    return nullptr;
}

// --------------------------------------------------------------------------- commands
void Bridge::applyProbeResult(g70::KeyboardBackend *found, const g70::DeviceInfo &inf) {
    if (active_ != found || info_.id != inf.id || offlinePreview_) {
        activateBackend(found, false);
    } else {
        info_ = inf;
        emit deviceChanged();
    }
    emit transportChanged(QString::fromStdString(inf.transport), inf.battery);
}

void Bridge::handleNoDevice() {
    if (!offlinePreview_) {
        clearBackend();
    } else {
        info_.transport = "none";
        emit deviceChanged();
    }
    emit transportChanged(QStringLiteral("none"), -1);
}

void Bridge::refresh(bool userInitiated) {
    submit(QStringLiteral("probe"), [this, userInitiated]() -> QString {
        setProgress(QStringLiteral("Scanning USB devices…"), -1.0);
        if (userInitiated) {
            std::lock_guard<std::mutex> lk(mu_);
            dismissedDrivers_.clear();
            promptedDrivers_.clear();
        }
        g70::KeyboardBackend *chosen = probeAnyBackend();
        lastPluggedHidIds_ = g70::enumeratePluggedHidIds();
        lastFoundBackend_ = chosen;
        lastFoundInfo_ = chosen ? chosen->info() : g70::DeviceInfo{};
        lastTransport_ = chosen ? lastFoundInfo_.transport : "none";
        lastDeviceId_ = chosen ? lastFoundInfo_.id : "";
        idleHousekeepingTicks_ = 0;

        if (!chosen) {
            onMain(this, [this] { handleNoDevice(); });
            return QStringLiteral("No supported keyboard detected");
        }

        const g70::DeviceInfo inf = chosen->info();
        onMain(this, [this, chosen, inf] { applyProbeResult(chosen, inf); });
        if (inf.transport == "dongle") {
            return inf.battery >= 0
                ? QStringLiteral("Connected over 2.4 GHz · Battery %1%").arg(inf.battery)
                : QStringLiteral("Connected over 2.4 GHz");
        }
        return QStringLiteral("Connected over USB");
    });
}

void Bridge::readBattery() {
    submit(QStringLiteral("battery"), [this]() -> QString {
        if (!active_ || offlinePreview_) return QStringLiteral("Keyboard not connected");
        const int b = active_->readBattery();
        const auto inf = active_->info();
        onMain(this, [this, inf, b] {
            info_ = inf;
            emit transportChanged(QString::fromStdString(inf.transport), b);
        });
        return b >= 0 ? QStringLiteral("Battery %1%").arg(b) : QStringLiteral("No battery reply");
    });
}

void Bridge::setColor(int index, const QString &hex) {
    if (index < 0 || size_t(index) >= keyColors_.size()) return;
    g70::Rgb rgb;
    if (!fromHex(hex, rgb)) return;
    auto &cur = keyColors_[size_t(index)];
    if (cur.r == rgb.r && cur.g == rgb.g && cur.b == rgb.b) return;
    if (strokeArmed_) {
        pushUndoSnapshot();
        strokeArmed_ = false;
    }
    snapshotPrev();
    cur = rgb;
    rebuildLut();
    emit colorChanged(index, hexOf(rgb));
}

void Bridge::fillAll(const QString &hex) {
    if (keyColors_.empty()) return;
    g70::Rgb rgb;
    if (!fromHex(hex, rgb)) return;
    pushUndoSnapshot();
    snapshotPrev();
    std::fill(keyColors_.begin(), keyColors_.end(), rgb);
    rebuildLut();
    emit colorsReset(colors());
}

void Bridge::applyPerKey(int brightness) {
    const auto cols = keyColors_;
    auto *dev = active_;
    const bool off = offlinePreview_;
    submit(QStringLiteral("table"), [dev, off, cols, brightness]() -> QString {
        if (!dev || off) throw g70::DeviceError("Connect keyboard to apply lighting");
        dev->applyPerKey(cols, brightness);
        return QStringLiteral("Per-key lighting applied");
    });
}

void Bridge::applyEffect(int effect, const QString &hexColor, int brightness, int speed,
                         int direction, bool colorful) {
    g70::Rgb rgb{255, 255, 255};
    fromHex(hexColor, rgb);
    auto *dev = active_;
    const bool off = offlinePreview_;
    submit(QStringLiteral("effect"), [=]() -> QString {
        if (!dev || off) throw g70::DeviceError("Connect keyboard to apply effect");
        dev->applyEffect(effect, rgb, brightness, speed, direction, colorful);
        return QStringLiteral("Effect applied");
    });
}

void Bridge::readLightBar() {
    auto *dev = active_;
    const bool off = offlinePreview_;
    if (!dev || off || !info_.caps.hasLightBar) return;
    submit(QStringLiteral("read_light_bar"), [this, dev]() -> QString {
        const auto st = dev->readLightBar();
        onMain(this, [this, st] {
            lightBar_ = st;
            emit lightBarChanged();
        });
        return QStringLiteral("Light bar settings loaded");
    });
}

void Bridge::applyLightBar(int effect, const QString &hexColor, int brightness, int speed, bool colorful) {
    g70::Rgb rgb{255, 255, 255};
    fromHex(hexColor, rgb);
    auto *dev = active_;
    const bool off = offlinePreview_;
    submit(QStringLiteral("light_bar"), [this, dev, off, effect, rgb, brightness, speed, colorful]() -> QString {
        if (!dev || off) throw g70::DeviceError("Connect keyboard to apply light bar");
        dev->applyLightBar(effect, rgb, brightness, speed, colorful);
        onMain(this, [this, effect, rgb, brightness, speed, colorful] {
            lightBar_.effectId = effect;
            lightBar_.color = rgb;
            lightBar_.brightness = brightness;
            lightBar_.speed = speed;
            lightBar_.colorful = colorful;
            emit lightBarChanged();
        });
        return QStringLiteral("Light bar applied");
    });
}

void Bridge::syncWithSystemTheme() {
    systemPalette_ = g70::resolveSystemPalette();
    updateThemeSyncWatcher();
    emit systemPaletteChanged();

    auto *dev = active_;
    const bool off = offlinePreview_;
    const g70::ThemeSyncConfig cfg = themeSync_;
    const g70::SystemPalette pal = systemPalette_;

    submit(QStringLiteral("theme_sync"), [this, dev, off, cfg, pal]() -> QString {
        if (!dev || off) throw g70::DeviceError("Connect keyboard to sync system theme");
        std::vector<g70::Rgb> appliedColors;
        g70::AppliedLightingState appliedState;
        const QString summary = g70::applyThemeSyncToBackend(*dev, cfg, pal, &appliedColors, &appliedState);
        onMain(this, [this, appliedColors, appliedState] {
            if (!appliedColors.empty() && appliedColors.size() == keyColors_.size()) {
                snapshotPrev();
                keyColors_ = appliedColors;
                rebuildLut();
                emit colorsReset(colors());
            }
            if (!appliedState.mode.isEmpty()) {
                QVariantMap uiState;
                uiState[QStringLiteral("mode")] = appliedState.mode;
                uiState[QStringLiteral("brightness")] = appliedState.brightness;
                if (appliedState.mode == QLatin1String("effects")) {
                    uiState[QStringLiteral("effectId")] = appliedState.effectId;
                    uiState[QStringLiteral("effectColor")] = g70::toHexString(appliedState.effectColor);
                    uiState[QStringLiteral("speed")] = appliedState.speed;
                    uiState[QStringLiteral("direction")] = appliedState.direction;
                    uiState[QStringLiteral("colorful")] = appliedState.colorful;
                }
                emit externalUiStateChanged(uiState);
            }
        });
        return summary;
    });
}

void Bridge::readKeys() {
    auto *dev = active_;
    const bool off = offlinePreview_;
    submit(QStringLiteral("read"), [this, dev, off]() -> QString {
        if (!dev || off) throw g70::DeviceError("Connect keyboard over USB to read lighting");
        const auto cols = dev->readPerKey();
        onMain(this, [this, cols] {
            if (cols.size() != keyColors_.size()) return;
            pushUndoSnapshot();
            snapshotPrev();
            keyColors_ = cols;
            rebuildLut();
            emit colorsReset(colors());
        });
        return QStringLiteral("Loaded per-key lighting from keyboard");
    });
}

void Bridge::readKeymapLayer(int layer) {
    auto *dev = active_;
    const bool off = offlinePreview_;
    submit(QStringLiteral("keymap"), [this, dev, off, layer]() -> QString {
        if (!dev || off) throw g70::DeviceError("Keyboard not connected");
        const auto labels = keycodeLabels(dev->readKeymapLayer(layer));
        onMain(this, [this, layer, labels] { emit keymapLayerLoaded(layer, labels); });
        return QStringLiteral("Loaded layer %1").arg(layer);
    });
}

void Bridge::setKeycode(int layer, int keyIndex, int keycode) {
    if (!active_ || offlinePreview_ || keyIndex < 0 || size_t(keyIndex) >= active_->layout().size()) return;
    const auto ks = active_->layout()[size_t(keyIndex)];
    auto *dev = active_;
    submit(QStringLiteral("setkey"), [this, dev, layer, ks, keycode]() -> QString {
        dev->setKeycode(layer, ks.row, ks.col, uint16_t(keycode));
        const auto labels = keycodeLabels(dev->readKeymapLayer(layer));
        onMain(this, [this, layer, labels] { emit keymapLayerLoaded(layer, labels); });
        return QStringLiteral("Key updated");
    });
}

// --------------------------------------------------------------------------- Hall-Effect & Device settings
QVariantList Bridge::pollingRates() const {
    QVariantList out;
    if (!active_) return out;
    for (int hz : info_.caps.pollingRates) out << hz;
    return out;
}

QVariantList Bridge::actuationData() const {
    QVariantList out;
    out.reserve(int(actuation_.size()));
    for (const auto &a : actuation_) {
        QVariantMap m;
        m.insert(QStringLiteral("actuationMm"), a.actuationMm);
        m.insert(QStringLiteral("rapidTrigger"), a.rapidTrigger);
        m.insert(QStringLiteral("rtPressMm"), a.rtPressMm);
        m.insert(QStringLiteral("rtReleaseMm"), a.rtReleaseMm);
        m.insert(QStringLiteral("deadzoneTopMm"), a.deadzoneTopMm);
        m.insert(QStringLiteral("deadzoneBottomMm"), a.deadzoneBottomMm);
        m.insert(QStringLiteral("deadzoneEnabled"), a.deadzoneEnabled);
        out << m;
    }
    return out;
}

QVariantList Bridge::socdPairs() const {
    QVariantList out;
    out.reserve(int(socdPairs_.size()));
    for (const auto &p : socdPairs_) {
        QVariantMap m;
        m.insert(QStringLiteral("keyA"), p.keyA);
        m.insert(QStringLiteral("keyB"), p.keyB);
        m.insert(QStringLiteral("mode"), p.mode);
        out << m;
    }
    return out;
}

void Bridge::readActuation() {
    auto *dev = active_;
    const bool off = offlinePreview_;
    if (!dev || off) {
        emit actuationChanged();
        return;
    }
    submit(QStringLiteral("read_actuation"), [this, dev]() -> QString {
        const auto data = dev->readActuationAll();
        onMain(this, [this, data] {
            if (!data.empty()) {
                actuation_ = data;
                emit actuationChanged();
            }
        });
        return QStringLiteral("Loaded actuation settings from keyboard");
    });
}

void Bridge::applyActuation(const QVariantList &keyIndices, double actuationMm, bool rapidTrigger,
                            double rtPressMm, double rtReleaseMm,
                            double deadzoneTopMm, double deadzoneBottomMm, bool deadzoneEnabled) {
    if (!active_) return;
    g70::KeyActuation cfg;
    cfg.actuationMm = std::clamp(actuationMm, info_.caps.minTravelMm, info_.caps.maxTravelMm);
    cfg.rapidTrigger = rapidTrigger;
    cfg.rtPressMm = std::clamp(rtPressMm, 0.01, info_.caps.maxTravelMm);
    cfg.rtReleaseMm = std::clamp(rtReleaseMm, 0.01, info_.caps.maxTravelMm);
    cfg.deadzoneTopMm = std::clamp(deadzoneTopMm, 0.0, 1.0);
    cfg.deadzoneBottomMm = std::clamp(deadzoneBottomMm, 0.0, 1.0);
    cfg.deadzoneEnabled = deadzoneEnabled;

    std::vector<int> targets;
    targets.reserve(size_t(keyIndices.size()));
    for (const QVariant &v : keyIndices) {
        const int idx = v.toInt();
        if (idx >= 0 && size_t(idx) < actuation_.size()) targets.push_back(idx);
    }
    if (targets.empty()) {
        for (size_t i = 0; i < actuation_.size(); ++i) targets.push_back(int(i));
    }

    for (int idx : targets) actuation_[size_t(idx)] = cfg;
    emit actuationChanged();

    if (offlinePreview_) {
        emit jobDone(QStringLiteral("actuation"), true,
                     QStringLiteral("Updated %1 key(s) in offline preview").arg(targets.size()));
        return;
    }

    auto *dev = active_;
    submit(QStringLiteral("actuation"), [dev, targets, cfg]() -> QString {
        dev->applyActuation(targets, cfg);
        return QStringLiteral("Applied actuation to %1 key(s)").arg(targets.size());
    });
}

void Bridge::setLiveTravelActive(bool active) {
    if (liveTravelActive_ == active) return;
    liveTravelActive_ = active;
    emit liveTravelActiveChanged();
    if (liveTravelActive_) {
        if (!offlinePreview_ && active_ && info_.caps.hasLiveTravel) {
            liveTravelTimer_.start();
        }
    } else {
        liveTravelTimer_.stop();
        if (!offlinePreview_ && active_) {
            auto *dev = active_;
            submit(QStringLiteral("stop_travel"), [dev]() -> QString {
                dev->stopLiveTravel();
                return {};
            });
        }
        for (int i = 0; i < liveTravel_.size(); ++i) liveTravel_[i] = 0.0;
        emit liveTravelChanged();
    }
}

void Bridge::readDeviceSettings() {
    auto *dev = active_;
    const bool off = offlinePreview_;
    if (!dev || off) {
        emit deviceSettingsChanged();
        return;
    }
    const auto caps = info_.caps;
    submit(QStringLiteral("device_settings"), [this, dev, caps]() -> QString {
        int hz = pollingRate_;
        int prof = activeProfileSlot_;
        bool wl = winLock_;
        bool mm = macMode_;
        std::vector<g70::SocdPair> pairs = socdPairs_;
        try { if (caps.hasPollingRate) hz = dev->readPollingRate(); } catch (...) {}
        try { if (caps.profileCount > 0) prof = dev->readActiveProfile(); } catch (...) {}
        try { wl = dev->readWinLock(); } catch (...) {}
        try { mm = dev->readMacMode(); } catch (...) {}
        try { if (caps.hasSocd) pairs = dev->readSocdPairs(); } catch (...) {}
        onMain(this, [this, hz, prof, wl, mm, pairs] {
            pollingRate_ = hz;
            activeProfileSlot_ = prof;
            winLock_ = wl;
            macMode_ = mm;
            socdPairs_ = pairs;
            emit deviceSettingsChanged();
        });
        return QStringLiteral("Loaded device settings");
    });
}

void Bridge::setPollingRate(int hz) {
    if (!active_) return;
    pollingRate_ = hz;
    emit deviceSettingsChanged();
    if (offlinePreview_) {
        emit jobDone(QStringLiteral("polling_rate"), true,
                     QStringLiteral("Polling rate set to %1 Hz (offline preview)").arg(hz));
        return;
    }
    auto *dev = active_;
    submit(QStringLiteral("polling_rate"), [dev, hz]() -> QString {
        dev->setPollingRate(hz);
        return QStringLiteral("Polling rate set to %1 Hz").arg(hz);
    });
}

void Bridge::setActiveProfileSlot(int slot) {
    if (!active_) return;
    activeProfileSlot_ = slot;
    emit deviceSettingsChanged();
    if (offlinePreview_) {
        emit jobDone(QStringLiteral("profile_slot"), true,
                     QStringLiteral("Switched to onboard profile %1 (offline preview)").arg(slot + 1));
        return;
    }
    auto *dev = active_;
    submit(QStringLiteral("profile_slot"), [this, dev, slot]() -> QString {
        dev->setActiveProfile(slot);
        onMain(this, [this] { readActuation(); });
        return QStringLiteral("Switched to onboard profile %1").arg(slot + 1);
    });
}

void Bridge::setWinLock(bool locked) {
    if (!active_) return;
    winLock_ = locked;
    emit deviceSettingsChanged();
    if (offlinePreview_) return;
    auto *dev = active_;
    submit(QStringLiteral("win_lock"), [dev, locked]() -> QString {
        dev->setWinLock(locked);
        return locked ? QStringLiteral("Win Lock enabled") : QStringLiteral("Win Lock disabled");
    });
}

void Bridge::setMacMode(bool isMac) {
    if (!active_) return;
    macMode_ = isMac;
    emit deviceSettingsChanged();
    if (offlinePreview_) return;
    auto *dev = active_;
    submit(QStringLiteral("mac_mode"), [dev, isMac]() -> QString {
        dev->setMacMode(isMac);
        return isMac ? QStringLiteral("Switched to Mac mode") : QStringLiteral("Switched to Windows mode");
    });
}

void Bridge::addSocdPair(int keyA, int keyB, int mode) {
    if (!active_ || keyA < 0 || keyB < 0 || keyA == keyB) return;
    // Remove any existing pair referencing keyA or keyB
    socdPairs_.erase(std::remove_if(socdPairs_.begin(), socdPairs_.end(),
                                    [&](const g70::SocdPair &p) {
                                        return p.keyA == keyA || p.keyB == keyA ||
                                               p.keyA == keyB || p.keyB == keyB;
                                    }),
                     socdPairs_.end());
    socdPairs_.push_back({keyA, keyB, mode});
    emit deviceSettingsChanged();

    if (offlinePreview_) {
        emit jobDone(QStringLiteral("socd"), true, QStringLiteral("SOCD pair saved (offline preview)"));
        return;
    }
    auto *dev = active_;
    submit(QStringLiteral("socd"), [dev, keyA, keyB, mode]() -> QString {
        dev->setSocdPair(keyA, keyB, mode);
        return QStringLiteral("SOCD pair saved to keyboard");
    });
}

void Bridge::removeSocdPair(int keyA, int keyB) {
    if (!active_) return;
    socdPairs_.erase(std::remove_if(socdPairs_.begin(), socdPairs_.end(),
                                    [&](const g70::SocdPair &p) {
                                        return (p.keyA == keyA && p.keyB == keyB) ||
                                               (p.keyA == keyB && p.keyB == keyA);
                                    }),
                     socdPairs_.end());
    emit deviceSettingsChanged();

    if (offlinePreview_) {
        emit jobDone(QStringLiteral("socd"), true, QStringLiteral("SOCD pair removed (offline preview)"));
        return;
    }
    auto *dev = active_;
    submit(QStringLiteral("socd"), [dev, keyA, keyB]() -> QString {
        dev->removeSocdKey(keyA);
        dev->removeSocdKey(keyB);
        return QStringLiteral("SOCD pair removed from keyboard");
    });
}

// --------------------------------------------------------------------------- live effect preview
void Bridge::updatePreviewTimerState() {
    if (!active_ || !previewActive_ || !livePreviewEnabled_ || windowHidden_) {
        previewTimer_.stop();
        return;
    }
    g70::PreviewKind kind = g70::PreviewKind::Solid;
    for (const auto &e : active_->effects()) {
        if (e.id == previewEffect_) {
            kind = e.preview;
            break;
        }
    }
    if (!g70::isAnimatedPreviewKind(kind)) {
        previewTimer_.stop();
        return;
    }
    const int targetInterval = windowActive_ ? 33 : 66;
    if (previewTimer_.interval() != targetInterval) {
        previewTimer_.setInterval(targetInterval);
    }
    if (!previewTimer_.isActive()) {
        previewTimer_.start();
    }
}

void Bridge::setWindowActive(bool active) {
    if (windowActive_ == active) return;
    windowActive_ = active;
    updatePreviewTimerState();
    emit windowActiveChanged();
}

void Bridge::setWindowHidden(bool hidden) {
    if (windowHidden_ == hidden) return;
    windowHidden_ = hidden;
    if (!windowHidden_ && previewActive_ && livePreviewEnabled_) {
        renderEffectFrame();
    }
    updatePreviewTimerState();
    emit windowHiddenChanged();
}

void Bridge::setPreviewActive(bool active) {
    if (previewActive_ == active) return;
    previewActive_ = active;
    if (previewActive_ && livePreviewEnabled_ && !windowHidden_) {
        renderEffectFrame();
    }
    updatePreviewTimerState();
    emit previewActiveChanged();
}

void Bridge::setEffectPreview(int effect, const QString &hexColor, int speed, int direction, bool colorful) {
    previewEffect_ = effect;
    fromHex(hexColor, previewColor_);
    previewSpeed_ = std::clamp(speed, 0, 5);
    previewDirection_ = std::clamp(direction, 0, 3);
    previewColorful_ = colorful;
    if (previewActive_ && livePreviewEnabled_ && !windowHidden_) renderEffectFrame();
    updatePreviewTimerState();
}

void Bridge::triggerPreviewKey(int index) {
    if (index < 0 || size_t(index) >= keyPos_.size()) return;
    triggerKeyIdx_ = index;
    triggerX_ = keyPos_[size_t(index)].nx;
    triggerY_ = keyPos_[size_t(index)].ny;
    triggerTime_ = previewClock_.elapsed() / 1000.0;
    if (previewActive_ && livePreviewEnabled_) renderEffectFrame();
}

void Bridge::renderEffectFrame() {
    if (!active_) return;

    g70::EffectPreviewParams params;
    params.kind = g70::PreviewKind::Solid;
    for (const auto &e : active_->effects()) {
        if (e.id == previewEffect_) {
            params.kind = e.preview;
            break;
        }
    }
    params.color = previewColor_;
    params.speed = previewSpeed_;
    params.direction = previewDirection_;
    params.colorful = previewColorful_;
    params.elapsedSec = previewClock_.elapsed() / 1000.0;
    params.triggerX = triggerX_;
    params.triggerY = triggerY_;
    params.triggerTime = triggerTime_;
    params.triggerKeyIdx = triggerKeyIdx_;
    params.wantArtOutputs = artPack_.valid;

    auto frame = g70::renderEffectPreviewFrame(params, keyPos_, keySlots_, keyRects_, active_->layout());
    if (artPack_.valid) {
        previewLut_ = std::move(frame.lut);
        previewLightmap_ = std::move(frame.lightmap);
        ++previewLutVersion_;
        emit previewLutChanged();
    } else {
        previewColors_ = std::move(frame.hexColors);
        emit previewColorsChanged();
    }
}

// --------------------------------------------------------------------------- worker
void Bridge::submit(const QString &op, std::function<QString()> fn) {
    auto job = [this, op, fn = std::move(fn)] {
        bool ok = true;
        QString msg;
        try {
            msg = fn();
        } catch (const std::exception &e) {
            ok = false;
            msg = QString::fromUtf8(e.what());
        }
        onMain(this, [this, op, ok, msg] { emit jobDone(op, ok, msg); });
    };
    {
        std::lock_guard<std::mutex> lk(mu_);
        const bool wasIdle = !workerBusy_;
        workerBusy_ = true;
        jobs_.push_back(std::move(job));
        if (wasIdle) {
            onMain(this, [this] {
                busy_ = true;
                emit busyChanged(true);
            });
        }
    }
    cv_.notify_one();
}

void Bridge::workerLoop() {
    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> lk(mu_);
            const bool woken = cv_.wait_for(lk, std::chrono::milliseconds(2000),
                                            [this] { return stop_ || !jobs_.empty(); });
            if (stop_) return;
            if (woken && !jobs_.empty()) {
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
        }
        if (job) {
            job();
            std::lock_guard<std::mutex> lk(mu_);
            if (jobs_.empty()) {
                workerBusy_ = false;
                onMain(this, [this] {
                    busy_ = false;
                    busyMessage_.clear();
                    busyProgress_ = -1.0;
                    emit busyProgressChanged();
                    emit busyChanged(false);
                });
            }
        } else {
            housekeeping();
        }
    }
}

void Bridge::housekeeping() {
    using namespace std::chrono;
    g70::HidBusLock busLock = g70::HidBusLock::tryLock();
    if (!busLock) {
        // Another linux-keyboards process (e.g. CLI sync/color/watch) is talking to the keyboard.
        // Skip this tick so we never collide on HID reports or falsely drop to the empty state.
        return;
    }

    const std::set<std::string> pluggedIds = g70::enumeratePluggedHidIds();
    const bool usbChanged = (pluggedIds != lastPluggedHidIds_);
    bool hasWirelessPossibility = (lastTransport_ == "dongle");
    if (!hasWirelessPossibility && lastTransport_ == "none") {
        for (const std::string &id : pluggedIds) {
            if (g70::isLogitechReceiverId(id)) {
                hasWirelessPossibility = true;
                break;
            }
        }
    }

    const bool shouldProbe = usbChanged || (hasWirelessPossibility && (++idleHousekeepingTicks_ >= 3));
    if (!shouldProbe) {
        if (lastFoundBackend_ && lastFoundInfo_.caps.hasBattery) {
            const auto now = steady_clock::now();
            const int pollSec = batteryPollSeconds_.load();
            if (lastBatteryAt_.time_since_epoch().count() == 0 || now - lastBatteryAt_ >= seconds(pollSec)) {
                lastBatteryAt_ = now;
                const int pct = lastFoundBackend_->readBattery();
                if (pct != lastBattery_) {
                    lastBattery_ = pct;
                    onMain(this, [this, pct] { emit transportChanged(QStringLiteral("dongle"), pct); });
                }
            }
        }
        return;
    }

    idleHousekeepingTicks_ = 0;
    lastPluggedHidIds_ = pluggedIds;
    g70::KeyboardBackend *found = probeAnyBackend();

    if (!found && lastTransport_ != "none") {
        // Require 2 consecutive misses before tearing down the active device so a single
        // transient HID busy/timeout never flashes the UI into the empty state.
        if (++consecutiveMisses_ < 2) {
            return;
        }
    } else {
        consecutiveMisses_ = 0;
    }

    const g70::DeviceInfo inf = found ? found->info() : g70::DeviceInfo{};
    lastFoundBackend_ = found;
    lastFoundInfo_ = inf;
    const std::string curTransport = found ? inf.transport : "none";
    const std::string curId = found ? inf.id : "";
    const bool changed = (curTransport != lastTransport_) || (curId != lastDeviceId_);

    if (changed) {
        lastTransport_ = curTransport;
        lastDeviceId_ = curId;
        lastBattery_ = inf.battery;
        lastBatteryAt_ = steady_clock::now();
        onMain(this, [this, found, inf] {
            if (found) applyProbeResult(found, inf);
            else handleNoDevice();
        });
        return;
    }

    if (found && inf.caps.hasBattery) {
        const auto now = steady_clock::now();
        const int pollSec = batteryPollSeconds_.load();
        if (lastBatteryAt_.time_since_epoch().count() == 0 || now - lastBatteryAt_ >= seconds(pollSec)) {
            lastBatteryAt_ = now;
            const int pct = found->readBattery();
            if (pct != lastBattery_) {
                lastBattery_ = pct;
                onMain(this, [this, pct] { emit transportChanged(QStringLiteral("dongle"), pct); });
            }
        }
    }
}
