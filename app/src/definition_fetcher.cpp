#include "definition_fetcher.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

namespace g70 {

namespace {

bool httpGet(const QString &urlStr, QByteArray &outBody, int timeoutMs = 5000) {
    QNetworkAccessManager nam;
    QNetworkRequest req{QUrl(urlStr)};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("linux-keyboards/0.1"));

    QNetworkReply *reply = nam.get(req);
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, reply, &QNetworkReply::abort);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);
    loop.exec();
    timer.stop();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool ok = (reply->error() == QNetworkReply::NoError && status >= 200 && status < 300);
    if (ok) outBody = reply->readAll();
    reply->deleteLater();
    return ok && !outBody.isEmpty();
}

bool writeAtomically(const QString &path, const QByteArray &data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    const QString tmp = path + QStringLiteral(".tmp");
    QFile f(tmp);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    if (f.write(data) != data.size()) {
        f.close();
        QFile::remove(tmp);
        return false;
    }
    f.close();
    QFile::remove(path);
    return QFile::rename(tmp, path);
}

QString formatDeviceId(uint16_t vid, uint16_t pid) {
    return QStringLiteral("%1_%2")
        .arg(vid, 4, 16, QLatin1Char('0'))
        .arg(pid, 4, 16, QLatin1Char('0'))
        .toLower();
}

}  // namespace

QString DefinitionFetcher::cacheRoot() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
                      + QStringLiteral("/linux-keyboards");
    QDir().mkpath(dir);
    return dir;
}

QString DefinitionFetcher::cachedViaDir() {
    const QString dir = cacheRoot() + QStringLiteral("/via");
    QDir().mkpath(dir);
    return dir;
}

QString DefinitionFetcher::cachedPresetsDir() {
    const QString dir = cacheRoot() + QStringLiteral("/presets");
    QDir().mkpath(dir);
    return dir;
}

QString DefinitionFetcher::fetchViaDefinition(uint16_t vid, uint16_t pid, bool forceRefresh) {
    if (vid == 0 && pid == 0) return {};
    const QString devId = formatDeviceId(vid, pid);
    const QString cachePath = cachedViaDir() + QLatin1Char('/') + devId + QStringLiteral(".json");
    const QString missMarker = cachedViaDir() + QLatin1Char('/') + devId + QStringLiteral(".miss");

    if (!forceRefresh) {
        if (QFileInfo::exists(cachePath)) return cachePath;
        // Avoid re-querying on every probe if we already checked and it wasn't on usevia.app
        if (QFileInfo::exists(missMarker)) return {};
    }

    const uint32_t decId = (uint32_t(vid) << 16) | uint32_t(pid);
    const QStringList urls = {
        QStringLiteral("https://www.usevia.app/definitions/v3/%1.json").arg(decId),
        QStringLiteral("https://www.usevia.app/definitions/v2/%1.json").arg(decId),
    };

    for (const QString &url : urls) {
        QByteArray body;
        if (!httpGet(url, body)) continue;
        const QJsonDocument doc = QJsonDocument::fromJson(body);
        if (!doc.isObject() || doc.object().isEmpty()) continue;
        if (writeAtomically(cachePath, body)) {
            QFile::remove(missMarker);
            return cachePath;
        }
    }

    // Record a lightweight miss marker so we don't spam HTTP on every 1.5s housekeeping tick
    writeAtomically(missMarker, QByteArrayLiteral("0"));
    return {};
}

QByteArray DefinitionFetcher::fetchRemoteIndex(const QString &repoRawBaseUrl, bool forceRefresh) {
    const QString base = repoRawBaseUrl.trimmed();
    if (base.isEmpty()) return {};
    const QString indexPath = cachedPresetsDir() + QStringLiteral("/index.json");
    if (!forceRefresh && QFileInfo::exists(indexPath)) {
        QFile f(indexPath);
        if (f.open(QIODevice::ReadOnly)) return f.readAll();
    }

    QString url = base;
    if (!url.endsWith(QLatin1Char('/'))) url += QLatin1Char('/');
    url += QStringLiteral("index.json");

    QByteArray body;
    if (!httpGet(url, body)) return {};
    if (!QJsonDocument::fromJson(body).isObject()) return {};
    writeAtomically(indexPath, body);
    return body;
}

QString DefinitionFetcher::fetchRemotePreset(const std::string &deviceId,
                                             const QString &repoRawBaseUrl,
                                             bool forceRefresh) {
    const QString id = QString::fromStdString(deviceId).trimmed().toLower();
    const QString base = repoRawBaseUrl.trimmed();
    if (id.isEmpty() || base.isEmpty()) return {};

    const QString targetDir = cachedPresetsDir() + QLatin1Char('/') + id;
    const QString manifestPath = targetDir + QStringLiteral("/manifest.json");
    if (!forceRefresh && QFileInfo::exists(manifestPath)) return targetDir;

    QString urlPrefix = base;
    if (!urlPrefix.endsWith(QLatin1Char('/'))) urlPrefix += QLatin1Char('/');
    urlPrefix += QStringLiteral("keyboards/") + id + QLatin1Char('/');

    QByteArray manifestBytes;
    if (!httpGet(urlPrefix + QStringLiteral("manifest.json"), manifestBytes)) return {};
    if (!QJsonDocument::fromJson(manifestBytes).isObject()) return {};

    QDir().mkpath(targetDir);
    if (!writeAtomically(manifestPath, manifestBytes)) return {};

    const QStringList optionalFiles = {
        QStringLiteral("layout.json"),
        QStringLiteral("via.json"),
        QStringLiteral("keyrects.json"),
        QStringLiteral("art_base.png"),
        QStringLiteral("art_slot.png"),
        QStringLiteral("art_glow.png"),
        QStringLiteral("art_normal.png"),
    };
    for (const QString &f : optionalFiles) {
        QByteArray data;
        if (httpGet(urlPrefix + f, data, 8000)) {
            writeAtomically(targetDir + QLatin1Char('/') + f, data);
        }
    }
    return targetDir;
}

}  // namespace g70
