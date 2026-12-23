// Bridge between QML and abstracted keyboard backends (Galaxy 70, QMK/VIA, etc.).
// All HID work runs on one worker thread.
#pragma once

#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QQuickImageProvider>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

#include "art_pack.h"
#include "backend_process.h"
#include "backend_via.h"
#include "definition_fetcher.h"
#include "effect_preview.h"
#include "keyboard_device.h"
#include "preset_lab.h"
#include "system_palette.h"

class Bridge;

// Serves the 144x1 colour LUTs and 160x64 blurred lightmaps to QML.
class LutProvider : public QQuickImageProvider {
public:
    explicit LutProvider(Bridge *bridge);
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    Bridge *bridge_;
};

class Bridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(int lutVersion READ lutVersion NOTIFY lutChanged)
    Q_PROPERTY(int lutPrevVersion READ lutPrevVersion NOTIFY lutPrevChanged)
    Q_PROPERTY(int previewLutVersion READ previewLutVersion NOTIFY previewLutChanged)
    Q_PROPERTY(bool previewActive READ previewActive WRITE setPreviewActive NOTIFY previewActiveChanged)
    Q_PROPERTY(bool windowActive READ windowActive WRITE setWindowActive NOTIFY windowActiveChanged)
    Q_PROPERTY(bool windowHidden READ windowHidden WRITE setWindowHidden NOTIFY windowHiddenChanged)
    Q_PROPERTY(QStringList previewColors READ previewColors NOTIFY previewColorsChanged)

    // Active device metadata & capabilities
    Q_PROPERTY(bool hasDevice READ hasDevice NOTIFY deviceChanged)
    Q_PROPERTY(bool isOfflinePreview READ isOfflinePreview NOTIFY deviceChanged)
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY deviceChanged)
    Q_PROPERTY(QString deviceId READ deviceId NOTIFY deviceChanged)
    Q_PROPERTY(QString backendKind READ backendKind NOTIFY deviceChanged)
    Q_PROPERTY(bool hasPerKeyRgb READ hasPerKeyRgb NOTIFY deviceChanged)
    Q_PROPERTY(bool hasEffects READ hasEffects NOTIFY deviceChanged)
    Q_PROPERTY(bool hasLightBar READ hasLightBar NOTIFY deviceChanged)
    Q_PROPERTY(int lightBarMaxBrightness READ lightBarMaxBrightness NOTIFY deviceChanged)
    Q_PROPERTY(int lightBarMaxSpeed READ lightBarMaxSpeed NOTIFY deviceChanged)
    Q_PROPERTY(int lightBarEffectId READ lightBarEffectId NOTIFY lightBarChanged)
    Q_PROPERTY(QString lightBarColor READ lightBarColor NOTIFY lightBarChanged)
    Q_PROPERTY(int lightBarBrightness READ lightBarBrightness NOTIFY lightBarChanged)
    Q_PROPERTY(int lightBarSpeed READ lightBarSpeed NOTIFY lightBarChanged)
    Q_PROPERTY(bool lightBarColorful READ lightBarColorful NOTIFY lightBarChanged)
    Q_PROPERTY(bool hasKeymap READ hasKeymap NOTIFY deviceChanged)
    Q_PROPERTY(bool hasReadBack READ hasReadBack NOTIFY deviceChanged)
    Q_PROPERTY(bool hasBattery READ hasBattery NOTIFY deviceChanged)
    Q_PROPERTY(int layerCount READ layerCount NOTIFY deviceChanged)
    Q_PROPERTY(bool hasSpecs READ hasSpecs NOTIFY deviceChanged)

    // Hall-Effect & Device / Performance capabilities
    Q_PROPERTY(bool hasActuation READ hasActuation NOTIFY deviceChanged)
    Q_PROPERTY(bool hasRapidTrigger READ hasRapidTrigger NOTIFY deviceChanged)
    Q_PROPERTY(bool hasDeadzone READ hasDeadzone NOTIFY deviceChanged)
    Q_PROPERTY(bool hasLiveTravel READ hasLiveTravel NOTIFY deviceChanged)
    Q_PROPERTY(bool hasSocd READ hasSocd NOTIFY deviceChanged)
    Q_PROPERTY(bool hasPollingRate READ hasPollingRate NOTIFY deviceChanged)
    Q_PROPERTY(int profileCount READ profileCount NOTIFY deviceChanged)
    Q_PROPERTY(double minTravelMm READ minTravelMm NOTIFY deviceChanged)
    Q_PROPERTY(double maxTravelMm READ maxTravelMm NOTIFY deviceChanged)
    Q_PROPERTY(double travelStepMm READ travelStepMm NOTIFY deviceChanged)
    Q_PROPERTY(QVariantList pollingRates READ pollingRates NOTIFY deviceChanged)
    Q_PROPERTY(QVariantList actuationData READ actuationData NOTIFY actuationChanged)
    Q_PROPERTY(QVariantList liveTravel READ liveTravel NOTIFY liveTravelChanged)
    Q_PROPERTY(bool liveTravelActive READ liveTravelActive WRITE setLiveTravelActive NOTIFY liveTravelActiveChanged)
    Q_PROPERTY(QVariantList socdPairs READ socdPairs NOTIFY deviceSettingsChanged)
    Q_PROPERTY(int pollingRate READ pollingRate NOTIFY deviceSettingsChanged)
    Q_PROPERTY(int activeProfileSlot READ activeProfileSlot NOTIFY deviceSettingsChanged)
    Q_PROPERTY(bool winLock READ winLock NOTIFY deviceSettingsChanged)
    Q_PROPERTY(bool macMode READ macMode NOTIFY deviceSettingsChanged)

    // Active art pack (false -> QML renders GenericKeyboard fallback)
    Q_PROPERTY(bool hasArtPack READ hasArtPack NOTIFY deviceChanged)
    Q_PROPERTY(QString artBaseUrl READ artBaseUrl NOTIFY deviceChanged)
    Q_PROPERTY(QString artSlotUrl READ artSlotUrl NOTIFY deviceChanged)
    Q_PROPERTY(QString artGlowUrl READ artGlowUrl NOTIFY deviceChanged)
    Q_PROPERTY(QString artNormalUrl READ artNormalUrl NOTIFY deviceChanged)
    Q_PROPERTY(int artWidth READ artWidth NOTIFY deviceChanged)
    Q_PROPERTY(int artHeight READ artHeight NOTIFY deviceChanged)
    Q_PROPERTY(int artVersion READ artVersion NOTIFY deviceChanged)

    // Profiles & undo/redo
    Q_PROPERTY(QStringList profileNames READ profileNames NOTIFY profilesChanged)
    Q_PROPERTY(QString activeProfile READ activeProfile NOTIFY profilesChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoChanged)

    // Persistent application settings
    Q_PROPERTY(bool forceGeneric READ forceGeneric WRITE setForceGeneric NOTIFY settingsChanged)
    Q_PROPERTY(bool livePreviewEnabled READ livePreviewEnabled WRITE setLivePreviewEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool liveApply READ liveApply WRITE setLiveApply NOTIFY settingsChanged)
    Q_PROPERTY(bool restoreSession READ restoreSession WRITE setRestoreSession NOTIFY settingsChanged)
    Q_PROPERTY(int batteryPollSeconds READ batteryPollSeconds WRITE setBatteryPollSeconds NOTIFY settingsChanged)
    Q_PROPERTY(QString customPresetsDir READ customPresetsDir WRITE setCustomPresetsDir NOTIFY settingsChanged)
    Q_PROPERTY(QString presetsRepoUrl READ presetsRepoUrl WRITE setPresetsRepoUrl NOTIFY settingsChanged)

    // Unified System Theme Sync (shared with `linux-keyboards sync` and `linux-keyboards watch`)
    Q_PROPERTY(bool themeSyncEnabled READ themeSyncEnabled WRITE setThemeSyncEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QString themeSyncStyle READ themeSyncStyle WRITE setThemeSyncStyle NOTIFY settingsChanged)
    Q_PROPERTY(int themeSyncBrightness READ themeSyncBrightness WRITE setThemeSyncBrightness NOTIFY settingsChanged)
    Q_PROPERTY(QString systemAccentHex READ systemAccentHex NOTIFY systemPaletteChanged)
    Q_PROPERTY(QString systemPaletteSource READ systemPaletteSource NOTIFY systemPaletteChanged)

    // Standard progress & driver-install state
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString busyMessage READ busyMessage NOTIFY busyProgressChanged)
    Q_PROPERTY(double busyProgress READ busyProgress NOTIFY busyProgressChanged)
    Q_PROPERTY(bool presetDownloading READ presetDownloading NOTIFY presetDownloadChanged)
    Q_PROPERTY(double presetDownloadProgress READ presetDownloadProgress NOTIFY presetDownloadChanged)
    Q_PROPERTY(QVariantMap pendingDriver READ pendingDriver NOTIFY pendingDriverChanged)
    Q_PROPERTY(bool driverInstalling READ driverInstalling NOTIFY driverInstallStateChanged)
    Q_PROPERTY(QString driverInstallError READ driverInstallError NOTIFY driverInstallStateChanged)

public:
    explicit Bridge(QObject *parent = nullptr);
    ~Bridge() override;

    Q_INVOKABLE QVariantList layout() const;
    Q_INVOKABLE QVariantList effects() const;
    Q_INVOKABLE QVariantList lightBarEffects() const;
    Q_INVOKABLE QStringList colors() const;
    Q_INVOKABLE QVariantList keyRects() const;
    Q_INVOKABLE QVariantList commonKeycodes() const;
    Q_INVOKABLE QString keyboardsDir() const { return g70::ArtPack::keyboardsDir(customPresetsDir_); }
    Q_INVOKABLE QVariantList deviceSpecs() const;
    Q_INVOKABLE QVariantList detectedHidDevices() const;

    // Session & named profiles
    Q_INVOKABLE QVariantMap loadSessionState() const;
    Q_INVOKABLE void saveSessionState(const QVariantMap &state);
    Q_INVOKABLE void saveProfile(const QString &name, const QVariantMap &state);
    Q_INVOKABLE QVariantMap loadProfile(const QString &name);
    Q_INVOKABLE void deleteProfile(const QString &name);

    // Offline preview & preset management
    Q_INVOKABLE void openOfflineDevice(const QString &backendId = QStringLiteral("galaxy70"));
    Q_INVOKABLE void openOfflinePreset(const QString &deviceId);
    Q_INVOKABLE void closeOfflineDevice();
    Q_INVOKABLE void reloadPresets();
    Q_INVOKABLE void fetchOnlineDefinitions(bool forceRefresh = false);
    Q_INVOKABLE void approveDriverInstall(const QString &backend);
    Q_INVOKABLE void cancelDriverInstall();
    Q_INVOKABLE void dismissDriverInstall(const QString &backend);
    Q_INVOKABLE void reopenDriverPrompt();
    Q_INVOKABLE void openPresetsFolder() const;

    // Preset Lab helpers
    Q_INVOKABLE void copyToClipboard(const QString &text) const;
    Q_INVOKABLE void openPath(const QString &pathOrUrl) const;
    Q_INVOKABLE QVariantMap scanSourceFolder(const QString &folderUrlOrPath) const;
    Q_INVOKABLE QVariantMap parseViaJson(const QString &fileUrlOrPath) const;
    Q_INVOKABLE QVariantList installedPresets() const;
    Q_INVOKABLE QVariantList installedDrivers() const;
    Q_INVOKABLE void compilePreset(const QVariantMap &spec);
    Q_INVOKABLE bool removeLocalPresetOverride(const QString &deviceId);
    Q_INVOKABLE bool removeDriver(const QString &backend);
    Q_INVOKABLE void openDriversFolder() const;
    Q_INVOKABLE QString exportPresetForPr(const QString &deviceId,
                                          const QString &destFolderUrlOrPath,
                                          bool includeSource = false) const;
    Q_INVOKABLE QString urlToLocalPath(const QString &urlOrPath) const;

    // Undo / redo
    Q_INVOKABLE void beginStroke();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    int lutVersion() const { return lutVersion_; }
    int lutPrevVersion() const { return lutPrevVersion_; }
    int previewLutVersion() const { return previewLutVersion_; }
    bool previewActive() const { return previewActive_; }
    bool windowActive() const { return windowActive_; }
    void setWindowActive(bool active);
    bool windowHidden() const { return windowHidden_; }
    void setWindowHidden(bool hidden);
    QStringList previewColors() const { return previewColors_; }

    bool hasDevice() const { return active_ != nullptr; }
    bool isOfflinePreview() const { return active_ != nullptr && offlinePreview_; }
    QString deviceName() const {
        if (!active_) return QStringLiteral("Linux Keyboards");
        if (!artPack_.manifestName.isEmpty()) return artPack_.manifestName;
        return QString::fromStdString(info_.name);
    }
    QString deviceId() const { return QString::fromStdString(info_.id); }
    QString backendKind() const { return QString::fromStdString(info_.backend); }
    bool hasPerKeyRgb() const { return active_ && info_.caps.hasPerKeyRgb; }
    bool hasEffects() const { return active_ && info_.caps.hasEffects; }
    bool hasLightBar() const { return active_ && info_.caps.hasLightBar; }
    int lightBarMaxBrightness() const { return active_ ? info_.caps.lightBarMaxBrightness : 4; }
    int lightBarMaxSpeed() const { return active_ ? info_.caps.lightBarMaxSpeed : 5; }
    int lightBarEffectId() const { return lightBar_.effectId; }
    QString lightBarColor() const { return hexOf(lightBar_.color); }
    int lightBarBrightness() const { return lightBar_.brightness; }
    int lightBarSpeed() const { return lightBar_.speed; }
    bool lightBarColorful() const { return lightBar_.colorful; }
    bool hasKeymap() const { return active_ && info_.caps.hasKeymap; }
    bool hasReadBack() const { return active_ && info_.caps.hasReadBack; }
    bool hasBattery() const { return active_ && info_.caps.hasBattery; }
    int layerCount() const { return active_ ? active_->layerCount() : 0; }
    bool hasSpecs() const { return active_ != nullptr; }

    bool hasActuation() const { return active_ && info_.caps.hasActuation; }
    bool hasRapidTrigger() const { return active_ && info_.caps.hasRapidTrigger; }
    bool hasDeadzone() const { return active_ && info_.caps.hasDeadzone; }
    bool hasLiveTravel() const { return active_ && info_.caps.hasLiveTravel; }
    bool hasSocd() const { return active_ && info_.caps.hasSocd; }
    bool hasPollingRate() const { return active_ && info_.caps.hasPollingRate; }
    int profileCount() const { return active_ ? info_.caps.profileCount : 0; }
    double minTravelMm() const { return active_ ? info_.caps.minTravelMm : 0.1; }
    double maxTravelMm() const { return active_ ? info_.caps.maxTravelMm : 3.4; }
    double travelStepMm() const { return active_ ? info_.caps.travelStepMm : 0.01; }
    QVariantList pollingRates() const;
    QVariantList actuationData() const;
    QVariantList liveTravel() const { return liveTravel_; }
    bool liveTravelActive() const { return liveTravelActive_; }
    QVariantList socdPairs() const;
    int pollingRate() const { return pollingRate_; }
    int activeProfileSlot() const { return activeProfileSlot_; }
    bool winLock() const { return winLock_; }
    bool macMode() const { return macMode_; }

    bool hasArtPack() const { return artPack_.valid; }
    QString artBaseUrl() const { return artPack_.baseUrl; }
    QString artSlotUrl() const { return artPack_.slotUrl; }
    QString artGlowUrl() const { return artPack_.glowUrl; }
    QString artNormalUrl() const { return artPack_.normalUrl; }
    int artWidth() const { return artPack_.width; }
    int artHeight() const { return artPack_.height; }
    int artVersion() const { return artVersion_; }

    QStringList profileNames() const { return profileNames_; }
    QString activeProfile() const { return activeProfile_; }
    bool canUndo() const { return !undoStack_.empty(); }
    bool canRedo() const { return !redoStack_.empty(); }

    bool forceGeneric() const { return forceGeneric_; }
    void setForceGeneric(bool v);
    bool livePreviewEnabled() const { return livePreviewEnabled_; }
    void setLivePreviewEnabled(bool v);
    bool liveApply() const { return liveApply_; }
    void setLiveApply(bool v);
    bool restoreSession() const { return restoreSession_; }
    void setRestoreSession(bool v);
    int batteryPollSeconds() const { return batteryPollSeconds_.load(); }
    void setBatteryPollSeconds(int secs);
    QString customPresetsDir() const { return customPresetsDir_; }
    void setCustomPresetsDir(const QString &dir);
    QString presetsRepoUrl() const { return presetsRepoUrl_; }
    void setPresetsRepoUrl(const QString &url);
    bool themeSyncEnabled() const { return themeSync_.enabled; }
    void setThemeSyncEnabled(bool v);
    QString themeSyncStyle() const { return themeSync_.style; }
    void setThemeSyncStyle(const QString &style);
    int themeSyncBrightness() const { return themeSync_.brightness; }
    void setThemeSyncBrightness(int b);
    QString systemAccentHex() const { return systemPalette_.accent.name(); }
    QString systemPaletteSource() const { return systemPalette_.source; }

    bool busy() const { return busy_; }
    QString busyMessage() const { return busyMessage_; }
    double busyProgress() const { return busyProgress_; }
    bool presetDownloading() const { return presetDownloading_; }
    double presetDownloadProgress() const { return presetDownloadProgress_; }
    QVariantMap pendingDriver() const { return pendingDriver_; }
    bool driverInstalling() const { return driverInstalling_; }
    QString driverInstallError() const { return driverInstallError_; }

    QImage lutImage() const { return lut_; }
    QImage lutPrevImage() const { return lutPrev_; }
    QImage previewLutImage() const { return previewLut_; }
    QImage lightmapImage() const { return lightmap_; }
    QImage lightmapPrevImage() const { return lightmapPrev_; }
    QImage previewLightmapImage() const { return previewLightmap_; }

public slots:
    void refresh(bool userInitiated = false);
    void readBattery();
    void setColor(int index, const QString &hex);
    void fillAll(const QString &hex);
    void applyPerKey(int brightness);
    void applyEffect(int effect, const QString &hexColor, int brightness, int speed,
                     int direction, bool colorful);
    void readLightBar();
    void applyLightBar(int effect, const QString &hexColor, int brightness, int speed, bool colorful);
    void syncWithSystemTheme();
    void readKeys();

    // VIA dynamic keymap
    void readKeymapLayer(int layer);
    void setKeycode(int layer, int keyIndex, int keycode);

    // Live effect preview
    void setPreviewActive(bool active);
    void setEffectPreview(int effect, const QString &hexColor, int speed, int direction, bool colorful);
    void triggerPreviewKey(int index);

    // Hall-Effect Actuation, Rapid Trigger, Deadzone, Live Travel & Device Settings
    void readActuation();
    void applyActuation(const QVariantList &keyIndices, double actuationMm, bool rapidTrigger,
                        double rtPressMm, double rtReleaseMm,
                        double deadzoneTopMm, double deadzoneBottomMm, bool deadzoneEnabled);
    void setLiveTravelActive(bool active);
    void readDeviceSettings();
    void setPollingRate(int hz);
    void setActiveProfileSlot(int slot);
    void setWinLock(bool locked);
    void setMacMode(bool isMac);
    void addSocdPair(int keyA, int keyB, int mode);
    void removeSocdPair(int keyA, int keyB);

signals:
    void deviceChanged();
    void lightBarChanged();
    void colorsReset(const QStringList &colors);
    void colorChanged(int index, const QString &hex);
    void statusChanged(const QString &status);
    void busyChanged(bool busy);
    void busyProgressChanged();
    void presetDownloadChanged();
    void pendingDriverChanged();
    void driverInstallStateChanged();
    void jobDone(const QString &op, bool ok, const QString &message);
    void transportChanged(const QString &kind, int battery);
    void keymapLayerLoaded(int layer, const QStringList &labels);
    void lutChanged();
    void lutPrevChanged();
    void previewLutChanged();
    void previewActiveChanged();
    void windowActiveChanged();
    void windowHiddenChanged();
    void previewColorsChanged();
    void profilesChanged();
    void undoChanged();
    void settingsChanged();
    void systemPaletteChanged();
    void externalUiStateChanged(const QVariantMap &state);
    void presetBuildLog(const QString &line);
    void presetBuildFinished(bool ok, const QString &deviceId, const QString &presetDir, const QString &message);
    void presetsFolderChanged();
    void driverInstallPrompt(const QString &backend, const QString &boardName,
                             const QString &deviceId, const QString &sha256,
                             qint64 sizeBytes, const QString &previewImageUrl);
    void actuationChanged();
    void liveTravelChanged();
    void liveTravelActiveChanged();
    void deviceSettingsChanged();

private:
    g70::KeyboardBackend *probeAnyBackend();
    QStringList presetsSearchRoots() const;
    void migrateLegacyCachedPresets();
    void migrateLegacyCachedDrivers();
    void setProgress(const QString &message, double progress = -1.0);
    void setPresetDownload(bool active, double progress = -1.0);
    void setPendingDriver(const QVariantMap &info);
    void activateBackend(g70::KeyboardBackend *backend, bool offline);
    void clearBackend();
    void loadSettings();
    void updatePresetsWatcher();
    void updateThemeSyncWatcher();
    void updateExternalStateWatcher();
    void updatePreviewTimerState();
    void onSystemThemeFilesChanged();
    void pollExternalLightingState();
    QJsonArray colorHexArray() const;
    void applyProbeResult(g70::KeyboardBackend *found, const g70::DeviceInfo &inf);
    void handleNoDevice();
    void refreshProfileList();
    void pushUndoSnapshot();
    void clearUndoHistory();
    void submit(const QString &op, std::function<QString()> fn);
    void workerLoop();
    void housekeeping();
    void snapshotPrev();
    void rebuildLut();
    void renderEffectFrame();
    QString hexOf(g70::Rgb c) const;
    bool fromHex(const QString &hex, g70::Rgb &out) const;

    std::unique_ptr<g70::ViaBackend> via_;
    std::map<std::string, std::unique_ptr<g70::ProcessBackend>> processBackends_;
    std::map<std::string, g70::DriverReleaseInfo> pendingDrivers_;
    std::set<std::string> promptedDrivers_;
    std::set<std::string> dismissedDrivers_;
    g70::KeyboardBackend *active_ = nullptr;
    bool offlinePreview_ = false;
    bool offlineCustomPreset_ = false;
    std::vector<g70::KeySpec> offlineLayout_;
    g70::DeviceInfo info_;
    g70::ArtPack artPack_;

    std::vector<g70::Rgb> keyColors_;
    std::vector<int> keySlots_;
    std::vector<g70::PreviewKeyPos> keyPos_;
    std::vector<std::array<double, 4>> keyRects_;
    QImage lut_, lutPrev_, previewLut_;
    QImage lightmap_, lightmapPrev_, previewLightmap_;
    QStringList previewColors_;
    int lutVersion_ = 0, lutPrevVersion_ = 0, previewLutVersion_ = 0;
    int artVersion_ = 0;

    // Undo / redo history
    std::vector<std::vector<g70::Rgb>> undoStack_;
    std::vector<std::vector<g70::Rgb>> redoStack_;
    bool strokeArmed_ = false;

    // Profiles
    QStringList profileNames_;
    QString activeProfile_;

    // Settings
    bool forceGeneric_ = false;
    bool livePreviewEnabled_ = true;
    bool liveApply_ = true;
    bool restoreSession_ = true;
    std::atomic<int> batteryPollSeconds_{15};
    QString customPresetsDir_;
    QString presetsRepoUrl_;
    g70::ThemeSyncConfig themeSync_;
    g70::SystemPalette systemPalette_;
    QFileSystemWatcher themeSyncWatcher_;
    QTimer themeSyncDebounce_;
    QFileSystemWatcher externalStateWatcher_;
    QTimer externalStateDebounce_;
    qint64 lastExternalStateTs_ = 0;
    QFileSystemWatcher presetsWatcher_;
    g70::PresetLabService presetLab_;

    // Effect preview state
    bool previewActive_ = false;
    bool windowActive_ = true;
    bool windowHidden_ = false;
    int previewEffect_ = 6;
    g70::Rgb previewColor_{10, 132, 255};
    int previewSpeed_ = 3;
    int previewDirection_ = 0;
    bool previewColorful_ = false;
    double triggerX_ = 0.5, triggerY_ = 0.5;
    double triggerTime_ = -10.0;
    int triggerKeyIdx_ = 40;
    QTimer previewTimer_;
    QElapsedTimer previewClock_;

    // Hall-Effect & Device / Performance state
    std::vector<g70::KeyActuation> actuation_;
    std::vector<g70::SocdPair> socdPairs_;
    QVariantList liveTravel_;
    bool liveTravelActive_ = false;
    QTimer liveTravelTimer_;
    int pollingRate_ = 1000;
    int activeProfileSlot_ = 0;
    bool winLock_ = false;
    bool macMode_ = false;
    g70::LightBarState lightBar_;

    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> jobs_;
    std::thread thread_;
    bool stop_ = false;
    bool workerBusy_ = false;
    bool busy_ = false;
    QString busyMessage_;
    double busyProgress_ = -1.0;
    bool presetDownloading_ = false;
    double presetDownloadProgress_ = -1.0;
    QVariantMap pendingDriver_;
    bool driverInstalling_ = false;
    QString driverInstallError_;
    std::atomic<bool> cancelDriverDownload_{false};
    std::string lastTransport_ = "none";
    std::string lastDeviceId_;
    std::set<std::string> lastPluggedHidIds_;
    g70::KeyboardBackend *lastFoundBackend_ = nullptr;
    g70::DeviceInfo lastFoundInfo_;
    int idleHousekeepingTicks_ = 0;
    int consecutiveMisses_ = 0;
    int lastBattery_ = -1;
    std::chrono::steady_clock::time_point lastBatteryAt_{};
};
