// Generic out-of-process keyboard backend talking newline-delimited JSON-RPC v1
// over stdin/stdout to a standalone driver binary (lk-driver-<backend>).
#pragma once

#include "keyboard_device.h"

#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>

#include <mutex>
#include <string>
#include <vector>

namespace g70 {

class ProcessBackend : public KeyboardBackend {
public:
    explicit ProcessBackend(std::string backendName);
    ~ProcessBackend() override;

    ProcessBackend(const ProcessBackend &) = delete;
    ProcessBackend &operator=(const ProcessBackend &) = delete;

    // Locate an installed or sibling-dev driver binary for `backend` (empty if not found).
    static QString findDriverBinary(const std::string &backend);

    void setPresetsContext(const QString &presetDir, const QStringList &presetsRoots);
    const std::string &backendName() const { return backendName_; }

    DeviceInfo info() const override;
    const std::vector<KeySpec> &layout() const override { return layout_; }
    const std::vector<EffectSpec> &effects() const override { return effects_; }
    const std::vector<EffectSpec> &lightBarEffects() const override { return lightBarEffects_; }

    bool probe() override;
    int readBattery() override;

    void applyPerKey(const std::vector<Rgb> &colors, int brightness) override;
    std::vector<Rgb> readPerKey() override;

    void applyEffect(int effectId, Rgb color, int brightness, int speed,
                     int direction, bool colorful) override;

    LightBarState readLightBar() override;
    void applyLightBar(int effectId, Rgb color, int brightness, int speed, bool colorful) override;

    std::vector<KeyActuation> readActuationAll() override;
    void applyActuation(const std::vector<int> &keyIndices, const KeyActuation &cfg) override;

    std::vector<double> pollLiveTravel() override;
    void stopLiveTravel() override;

    std::vector<SocdPair> readSocdPairs() override;
    void setSocdPair(int keyA, int keyB, int mode) override;
    void removeSocdKey(int keyIndex) override;

    int readPollingRate() override;
    void setPollingRate(int hz) override;
    int readActiveProfile() override;
    void setActiveProfile(int slot) override;
    bool readWinLock() override;
    void setWinLock(bool locked) override;
    bool readMacMode() override;
    void setMacMode(bool isMac) override;

private:
    bool ensureRunning();
    std::unique_lock<std::mutex> lockRunning();
    void stopProcess();
    QJsonValue call(const QString &method, const QJsonObject &params = {}, int timeoutMs = 4000);
    void refreshStaticMetadata();

    std::string backendName_;
    QString binaryPath_;
    QString presetDir_;
    QStringList presetsRoots_;

#ifdef _WIN32
    void *procHandle_ = nullptr;
    void *writeHandle_ = nullptr;
    void *readHandle_ = nullptr;
#else
    int pid_ = -1;
    int writeFd_ = -1;
    int readFd_ = -1;
#endif
    std::string readBuf_;
    int nextId_ = 1;
    mutable std::mutex rpcMu_;

    DeviceInfo info_;
    std::vector<KeySpec> layout_;
    std::vector<EffectSpec> effects_;
    std::vector<EffectSpec> lightBarEffects_;
    bool metadataLoaded_ = false;
};

}  // namespace g70
