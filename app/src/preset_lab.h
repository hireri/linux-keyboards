// Preset Lab service: source folder scanning, VIA JSON inspection, preset/driver listing,
// PR export, and asynchronous build_art.py compilation.
#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace g70 {

class PresetLabService : public QObject {
    Q_OBJECT
public:
    explicit PresetLabService(QObject *parent = nullptr);

    static QString urlToLocalPath(const QString &urlOrPath);
    static QVariantMap scanSourceFolder(const QString &folderUrlOrPath);
    static QVariantMap parseViaJson(const QString &fileUrlOrPath);
    static QVariantList installedPresets(const QString &keyboardsDir);
    static QVariantList installedDrivers();
    static QString exportPresetForPr(const QString &deviceId,
                                     const QString &keyboardsDir,
                                     const QString &destFolderUrlOrPath,
                                     bool includeSource = false);

    void compilePreset(const QVariantMap &spec, const QString &keyboardsDir);

signals:
    void buildLog(const QString &line);
    void buildFinished(bool ok, const QString &deviceId, const QString &presetDir, const QString &message);

private:
    QProcess *buildProc_ = nullptr;
    QString buildingDeviceId_;
    QString buildingPresetDir_;
};

}  // namespace g70
