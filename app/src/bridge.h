// Bridge between QML and abstracted keyboard backends (Galaxy 70, QMK/VIA, etc.).
// All HID work runs on one worker thread.
#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QQuickImageProvider>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

#include <array>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "art_pack.h"
#include "backend_galaxy70.h"
#include "backend_via.h"
#include "keyboard_device.h"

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
    Q_PROPERTY(QStringList previewColors READ previewColors NOTIFY previewColorsChanged)

    // Active device metadata & capabilities
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY deviceChanged)
    Q_PROPERTY(QString deviceId READ deviceId NOTIFY deviceChanged)
    Q_PROPERTY(QString backendKind READ backendKind NOTIFY deviceChanged)
    Q_PROPERTY(bool hasPerKeyRgb READ hasPerKeyRgb NOTIFY deviceChanged)
    Q_PROPERTY(bool hasEffects READ hasEffects NOTIFY deviceChanged)
    Q_PROPERTY(bool hasKeymap READ hasKeymap NOTIFY deviceChanged)
    Q_PROPERTY(bool hasReadBack READ hasReadBack NOTIFY deviceChanged)
    Q_PROPERTY(bool hasBattery READ hasBattery NOTIFY deviceChanged)
    Q_PROPERTY(int layerCount READ layerCount NOTIFY deviceChanged)

    // Active art pack (false -> QML renders GenericKeyboard fallback)
    Q_PROPERTY(bool hasArtPack READ hasArtPack NOTIFY deviceChanged)
    Q_PROPERTY(QString artBaseUrl READ artBaseUrl NOTIFY deviceChanged)
    Q_PROPERTY(QString artSlotUrl READ artSlotUrl NOTIFY deviceChanged)
    Q_PROPERTY(QString artGlowUrl READ artGlowUrl NOTIFY deviceChanged)
    Q_PROPERTY(QString artNormalUrl READ artNormalUrl NOTIFY deviceChanged)
    Q_PROPERTY(int artWidth READ artWidth NOTIFY deviceChanged)
    Q_PROPERTY(int artHeight READ artHeight NOTIFY deviceChanged)

public:
    explicit Bridge(QObject *parent = nullptr);
    ~Bridge() override;

    Q_INVOKABLE QVariantList layout() const;
    Q_INVOKABLE QVariantList effects() const;
    Q_INVOKABLE QStringList colors() const;
    Q_INVOKABLE QVariantList keyRects() const;
    Q_INVOKABLE QVariantList commonKeycodes() const;
    Q_INVOKABLE QString keyboardsDir() const { return g70::ArtPack::keyboardsDir(); }

    int lutVersion() const { return lutVersion_; }
    int lutPrevVersion() const { return lutPrevVersion_; }
    int previewLutVersion() const { return previewLutVersion_; }
    bool previewActive() const { return previewActive_; }
    QStringList previewColors() const { return previewColors_; }

    QString deviceName() const { return QString::fromStdString(info_.name); }
    QString deviceId() const { return QString::fromStdString(info_.id); }
    QString backendKind() const { return QString::fromStdString(info_.backend); }
    bool hasPerKeyRgb() const { return info_.caps.hasPerKeyRgb; }
    bool hasEffects() const { return info_.caps.hasEffects; }
    bool hasKeymap() const { return info_.caps.hasKeymap; }
    bool hasReadBack() const { return info_.caps.hasReadBack; }
    bool hasBattery() const { return info_.caps.hasBattery; }
    int layerCount() const { return active_ ? active_->layerCount() : 0; }

    bool hasArtPack() const { return artPack_.valid; }
    QString artBaseUrl() const { return artPack_.baseUrl; }
    QString artSlotUrl() const { return artPack_.slotUrl; }
    QString artGlowUrl() const { return artPack_.glowUrl; }
    QString artNormalUrl() const { return artPack_.normalUrl; }
    int artWidth() const { return artPack_.width; }
    int artHeight() const { return artPack_.height; }

    QImage lutImage() const { return lut_; }
    QImage lutPrevImage() const { return lutPrev_; }
    QImage previewLutImage() const { return previewLut_; }
    QImage lightmapImage() const { return lightmap_; }
    QImage lightmapPrevImage() const { return lightmapPrev_; }
    QImage previewLightmapImage() const { return previewLightmap_; }

public slots:
    void refresh();
    void readBattery();
    void setColor(int index, const QString &hex);
    void fillAll(const QString &hex);
    void applyPerKey(int brightness);
    void applyEffect(int effect, const QString &hexColor, int brightness, int speed,
                     int direction, bool colorful);
    void readKeys();

    // VIA dynamic keymap
    void readKeymapLayer(int layer);
    void setKeycode(int layer, int keyIndex, int keycode);

    // Live effect preview
    void setPreviewActive(bool active);
    void setEffectPreview(int effect, const QString &hexColor, int speed, int direction, bool colorful);
    void triggerPreviewKey(int index);

signals:
    void deviceChanged();
    void colorsReset(const QStringList &colors);
    void colorChanged(int index, const QString &hex);
    void statusChanged(const QString &status);
    void busyChanged(bool busy);
    void jobDone(const QString &op, bool ok, const QString &message);
    void transportChanged(const QString &kind, int battery);
    void keymapLayerLoaded(int layer, const QStringList &labels);
    void lutChanged();
    void lutPrevChanged();
    void previewLutChanged();
    void previewActiveChanged();
    void previewColorsChanged();

private:
    void activateBackend(g70::KeyboardBackend *backend);
    void submit(const QString &op, std::function<QString()> fn);
    void workerLoop();
    void housekeeping();
    void snapshotPrev();
    void rebuildLut();
    QImage buildLightmap(const QImage &lut) const;
    void renderEffectFrame();
    QString hexOf(g70::Rgb c) const;
    bool fromHex(const QString &hex, g70::Rgb &out) const;

    struct KeyPos {
        int slot;
        double nx, ny;
    };

    std::unique_ptr<g70::Galaxy70Backend> galaxy70_;
    std::unique_ptr<g70::ViaBackend> via_;
    g70::KeyboardBackend *active_ = nullptr;
    g70::DeviceInfo info_;
    g70::ArtPack artPack_;

    std::vector<g70::Rgb> keyColors_;
    std::vector<int> keySlots_;
    std::vector<KeyPos> keyPos_;
    std::vector<std::array<double, 4>> keyRects_;
    QImage lut_, lutPrev_, previewLut_;
    QImage lightmap_, lightmapPrev_, previewLightmap_;
    QStringList previewColors_;
    int lutVersion_ = 0, lutPrevVersion_ = 0, previewLutVersion_ = 0;

    // Effect preview state
    bool previewActive_ = false;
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

    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> jobs_;
    std::thread thread_;
    bool stop_ = false;
    std::string lastTransport_ = "none";
    std::string lastDeviceId_;
    int lastBattery_ = -1;
    std::chrono::steady_clock::time_point lastBatteryAt_{};
};
