#include "profile_store.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QStandardPaths>

namespace g70 {

namespace {

QString configRoot() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(dir);
    return dir;
}

bool readProfilesFile(const QString &deviceId, QJsonObject &out) {
    QFile f(ProfileStore::profilesFilePath(deviceId));
    if (!f.open(QIODevice::ReadOnly)) return false;
    out = QJsonDocument::fromJson(f.readAll()).object();
    return true;
}

void writeProfilesFile(const QString &deviceId, const QJsonObject &root) {
    QFile wf(ProfileStore::profilesFilePath(deviceId));
    if (wf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        wf.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    }
}

}  // namespace

QString ProfileStore::profilesFilePath(const QString &deviceId) {
    const QString dir = configRoot() + QStringLiteral("/profiles");
    QDir().mkpath(dir);
    return dir + QLatin1Char('/') + deviceId + QStringLiteral(".json");
}

QString ProfileStore::sessionFilePath(const QString &deviceId) {
    const QString dir = configRoot() + QStringLiteral("/sessions");
    QDir().mkpath(dir);
    return dir + QLatin1Char('/') + deviceId + QStringLiteral(".json");
}

QStringList ProfileStore::listProfiles(const QString &deviceId, QString *activeOut) {
    QStringList names;
    if (activeOut) activeOut->clear();
    if (deviceId.isEmpty()) return names;

    QJsonObject root;
    if (readProfilesFile(deviceId, root)) {
        const QJsonObject profiles = root.value(QStringLiteral("profiles")).toObject();
        names = profiles.keys();
        names.sort(Qt::CaseInsensitive);
        if (activeOut) {
            const QString last = root.value(QStringLiteral("active")).toString();
            if (names.contains(last)) *activeOut = last;
        }
    }
    return names;
}

QVariantMap ProfileStore::loadSession(const QString &deviceId) {
    if (deviceId.isEmpty()) return {};
    QFile f(sessionFilePath(deviceId));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
}

void ProfileStore::saveSession(const QString &deviceId, const QVariantMap &state, const QJsonArray &colors) {
    if (deviceId.isEmpty()) return;
    QJsonObject obj = QJsonObject::fromVariantMap(state);
    obj.insert(QStringLiteral("colors"), colors);

    QFile f(sessionFilePath(deviceId));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    }
}

void ProfileStore::saveProfile(const QString &deviceId, const QString &name,
                               const QVariantMap &state, const QJsonArray &colors) {
    const QString clean = name.trimmed();
    if (deviceId.isEmpty() || clean.isEmpty()) return;

    QJsonObject root;
    readProfilesFile(deviceId, root);
    QJsonObject profiles = root.value(QStringLiteral("profiles")).toObject();
    QJsonObject entry = QJsonObject::fromVariantMap(state);
    entry.insert(QStringLiteral("colors"), colors);
    profiles.insert(clean, entry);
    root.insert(QStringLiteral("profiles"), profiles);
    root.insert(QStringLiteral("active"), clean);
    writeProfilesFile(deviceId, root);
}

QJsonObject ProfileStore::loadProfile(const QString &deviceId, const QString &name) {
    if (deviceId.isEmpty()) return {};
    QJsonObject root;
    if (!readProfilesFile(deviceId, root)) return {};
    const QJsonObject profiles = root.value(QStringLiteral("profiles")).toObject();
    if (!profiles.contains(name)) return {};

    const QJsonObject entry = profiles.value(name).toObject();
    root.insert(QStringLiteral("active"), name);
    writeProfilesFile(deviceId, root);
    return entry;
}

void ProfileStore::deleteProfile(const QString &deviceId, const QString &name) {
    if (deviceId.isEmpty() || name.isEmpty()) return;
    QJsonObject root;
    if (!readProfilesFile(deviceId, root)) return;
    QJsonObject profiles = root.value(QStringLiteral("profiles")).toObject();
    profiles.remove(name);
    root.insert(QStringLiteral("profiles"), profiles);
    if (root.value(QStringLiteral("active")).toString() == name) {
        root.remove(QStringLiteral("active"));
    }
    writeProfilesFile(deviceId, root);
}

}  // namespace g70
