// JSON persistence for per-device session state and named lighting profiles.
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace g70 {

class ProfileStore {
public:
    static QString profilesFilePath(const QString &deviceId);
    static QString sessionFilePath(const QString &deviceId);

    static QStringList listProfiles(const QString &deviceId, QString *activeOut = nullptr);
    static QVariantMap loadSession(const QString &deviceId);
    static void saveSession(const QString &deviceId, const QVariantMap &state, const QJsonArray &colors);

    static void saveProfile(const QString &deviceId, const QString &name,
                            const QVariantMap &state, const QJsonArray &colors);
    static QJsonObject loadProfile(const QString &deviceId, const QString &name);
    static void deleteProfile(const QString &deviceId, const QString &name);
};

}  // namespace g70
