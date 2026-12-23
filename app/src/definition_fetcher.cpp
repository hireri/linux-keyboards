#include "definition_fetcher.h"
#include "art_pack.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

namespace g70 {

namespace {

bool httpGet(const QString &urlStr, QByteArray &outBody, int timeoutMs = 5000,
             const DefinitionFetcher::ProgressCallback &progressCb = {},
             const std::atomic<bool> *cancelFlag = nullptr) {
    if (cancelFlag && cancelFlag->load()) return false;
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

    QTimer cancelTimer;
    if (cancelFlag) {
        cancelTimer.setInterval(80);
        QObject::connect(&cancelTimer, &QTimer::timeout, [&cancelFlag, reply]() {
            if (cancelFlag->load()) reply->abort();
        });
        cancelTimer.start();
    }

    if (progressCb || cancelFlag) {
        QObject::connect(reply, &QNetworkReply::downloadProgress,
                         [&progressCb, cancelFlag, reply, &timer, timeoutMs](qint64 received, qint64 total) {
            if (cancelFlag && cancelFlag->load()) {
                reply->abort();
                return;
            }
            timer.start(timeoutMs);
            if (progressCb) progressCb(received, total);
        });
    }
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);
    loop.exec();
    timer.stop();
    cancelTimer.stop();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool ok = (!cancelFlag || !cancelFlag->load())
                 && (reply->error() == QNetworkReply::NoError && status >= 200 && status < 300);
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

QString DefinitionFetcher::installedDriversDir() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                      + QStringLiteral("/linux-keyboards/drivers");
    QDir().mkpath(dir);
    return dir;
}

QString DefinitionFetcher::cachedDriversDir() {
    return cacheRoot() + QStringLiteral("/drivers");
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
        const QFileInfo fi(indexPath);
        const qint64 ageSecs = fi.lastModified().secsTo(QDateTime::currentDateTime());
        if (ageSecs >= 0 && ageSecs < 6 * 3600) {
            QFile f(indexPath);
            if (f.open(QIODevice::ReadOnly)) return f.readAll();
        }
    }

    QString url = base;
    if (!url.endsWith(QLatin1Char('/'))) url += QLatin1Char('/');
    url += QStringLiteral("index.json");

    QByteArray body;
    if (!httpGet(url, body)) {
        // Offline fallback: return stale cached index if present
        if (QFileInfo::exists(indexPath)) {
            QFile f(indexPath);
            if (f.open(QIODevice::ReadOnly)) return f.readAll();
        }
        return {};
    }
    if (!QJsonDocument::fromJson(body).isObject()) return {};
    writeAtomically(indexPath, body);
    return body;
}

QString DefinitionFetcher::fetchRemotePreset(const std::string &deviceId,
                                             const QString &repoRawBaseUrl,
                                             bool forceRefresh,
                                             const QString &destRoot,
                                             const ProgressCallback &progressCb) {
    const QString id = QString::fromStdString(deviceId).trimmed().toLower();
    const QString base = repoRawBaseUrl.trimmed();
    if (id.isEmpty() || base.isEmpty()) return {};

    const QString presetsRoot = destRoot.trimmed().isEmpty() ? ArtPack::keyboardsDir() : destRoot.trimmed();
    QDir().mkpath(presetsRoot);
    const QString targetDir = presetsRoot + QLatin1Char('/') + id;
    const QString manifestPath = targetDir + QStringLiteral("/manifest.json");
    const QString missMarker = cachedPresetsDir() + QLatin1Char('/') + id + QStringLiteral(".miss");

    if (!forceRefresh) {
        if (QFileInfo::exists(manifestPath)) return targetDir;
        // Migrate legacy cached preset from ~/.cache/linux-keyboards/presets/<id> into keyboardsDir()
        const QString legacyDir = cachedPresetsDir() + QLatin1Char('/') + id;
        if (QFileInfo::exists(legacyDir + QStringLiteral("/manifest.json"))) {
            QDir().mkpath(targetDir);
            for (const QFileInfo &fi : QDir(legacyDir).entryInfoList(QDir::Files | QDir::NoDotAndDotDot)) {
                const QString dst = targetDir + QLatin1Char('/') + fi.fileName();
                QFile::remove(dst);
                QFile::copy(fi.absoluteFilePath(), dst);
            }
            writeAtomically(targetDir + QStringLiteral("/.online"), QByteArrayLiteral("1"));
            QDir(legacyDir).removeRecursively();
            if (QFileInfo::exists(manifestPath)) return targetDir;
        }
        if (QFileInfo::exists(missMarker)) {
            const qint64 ageSecs = QFileInfo(missMarker).lastModified().secsTo(QDateTime::currentDateTime());
            if (ageSecs >= 0 && ageSecs < 6 * 3600) return {};
        }
    }

    // Consult index.json first so we avoid 404s for boards not in the repo
    // and only download the exact files declared for this keyboard.
    bool hasIndex = false;
    bool foundInIndex = false;
    bool wantLayout = true;
    bool wantVia = true;
    bool wantArt = true;
    QString relPath = QStringLiteral("keyboards/") + id;

    const QByteArray indexBytes = fetchRemoteIndex(base, forceRefresh);
    if (!indexBytes.isEmpty()) {
        const QJsonObject idxRoot = QJsonDocument::fromJson(indexBytes).object();
        const QJsonArray keyboards = idxRoot.value(QStringLiteral("keyboards")).toArray();
        if (!keyboards.isEmpty()) {
            hasIndex = true;
            for (const QJsonValue &v : keyboards) {
                const QJsonObject obj = v.toObject();
                if (obj.value(QStringLiteral("id")).toString().trimmed().toLower() == id) {
                    foundInIndex = true;
                    const QString p = obj.value(QStringLiteral("path")).toString().trimmed();
                    if (!p.isEmpty()) relPath = p;
                    if (obj.contains(QStringLiteral("hasLayoutJson")))
                        wantLayout = obj.value(QStringLiteral("hasLayoutJson")).toBool(false);
                    if (obj.contains(QStringLiteral("hasViaJson")))
                        wantVia = obj.value(QStringLiteral("hasViaJson")).toBool(false);
                    if (obj.contains(QStringLiteral("hasArtPack")))
                        wantArt = obj.value(QStringLiteral("hasArtPack")).toBool(false);
                    break;
                }
            }
        }
    }

    if (hasIndex && !foundInIndex) {
        writeAtomically(missMarker, QByteArrayLiteral("0"));
        return {};
    }

    QString urlPrefix = base;
    if (!urlPrefix.endsWith(QLatin1Char('/'))) urlPrefix += QLatin1Char('/');
    urlPrefix += relPath;
    if (!urlPrefix.endsWith(QLatin1Char('/'))) urlPrefix += QLatin1Char('/');

    QByteArray manifestBytes;
    if (!httpGet(urlPrefix + QStringLiteral("manifest.json"), manifestBytes)) {
        writeAtomically(missMarker, QByteArrayLiteral("0"));
        return {};
    }
    if (!QJsonDocument::fromJson(manifestBytes).isObject()) return {};

    QDir().mkpath(targetDir);
    if (!writeAtomically(manifestPath, manifestBytes)) return {};
    QFile::remove(missMarker);

    QStringList filesToFetch;
    if (wantLayout) filesToFetch << QStringLiteral("layout.json");
    if (wantVia)    filesToFetch << QStringLiteral("via.json");
    if (wantArt) {
        filesToFetch << QStringLiteral("keyrects.json")
                     << QStringLiteral("art_base.png")
                     << QStringLiteral("art_slot.png")
                     << QStringLiteral("art_glow.png")
                     << QStringLiteral("art_normal.png");
    }

    const qint64 totalFiles = 1 + filesToFetch.size();
    qint64 completedFiles = 1;
    if (progressCb) progressCb(completedFiles, totalFiles);

    for (const QString &f : filesToFetch) {
        QByteArray data;
        if (httpGet(urlPrefix + f, data, 8000)) {
            writeAtomically(targetDir + QLatin1Char('/') + f, data);
        }
        ++completedFiles;
        if (progressCb) progressCb(completedFiles, totalFiles);
    }
    writeAtomically(targetDir + QStringLiteral("/.online"), QByteArrayLiteral("1"));
    return targetDir;
}

namespace {

QString hostDriverArchKey() {
#if defined(_WIN32)
#if defined(_M_ARM64) || defined(__aarch64__)
    return QStringLiteral("windows-arm64");
#else
    return QStringLiteral("windows-x86_64");
#endif
#elif defined(__APPLE__)
#if defined(__aarch64__) || defined(__arm64__)
    return QStringLiteral("macos-arm64");
#else
    return QStringLiteral("macos-x86_64");
#endif
#elif defined(__aarch64__) || defined(_M_ARM64)
    return QStringLiteral("linux-aarch64");
#elif defined(__x86_64__) || defined(_M_X64)
    return QStringLiteral("linux-x86_64");
#else
    return {};
#endif
}

bool matchesHostBinaryHeader(const QByteArray &data) {
#if defined(_WIN32)
    return data.size() >= 64 && data[0] == 'M' && data[1] == 'Z';
#elif defined(__APPLE__)
    if (data.size() < 4) return false;
    const uint32_t magic = (uint32_t(uint8_t(data[0])) << 24) |
                           (uint32_t(uint8_t(data[1])) << 16) |
                           (uint32_t(uint8_t(data[2])) << 8) |
                           uint32_t(uint8_t(data[3]));
    return magic == 0xFEEDFACFu || magic == 0xCFFAEDFEu || magic == 0xCAFEBABEu || magic == 0xBEBAFECAu;
#else
    if (data.size() < 64 ||
        data[0] != 0x7f || data[1] != 'E' || data[2] != 'L' || data[3] != 'F' ||
        uint8_t(data[4]) != 2) {
        return false;
    }
    const uint16_t machine = uint16_t(uint8_t(data[18])) | (uint16_t(uint8_t(data[19])) << 8);
#if defined(__aarch64__) || defined(_M_ARM64)
    return machine == 0x00B7;  // EM_AARCH64
#elif defined(__x86_64__) || defined(_M_X64)
    return machine == 0x003E;  // EM_X86_64
#else
    (void)machine;
    return false;
#endif
#endif
}

// Derive https://github.com/<owner>/<repo>/releases/download/drivers/drivers.json
// from https://raw.githubusercontent.com/<owner>/<repo>/<branch>
QString deriveDriversManifestUrl(const QString &repoRawBaseUrl) {
    const QUrl u(repoRawBaseUrl.trimmed());
    if (u.host() == QLatin1String("raw.githubusercontent.com")) {
        const QStringList parts = u.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (parts.size() >= 2) {
            return QStringLiteral("https://github.com/%1/%2/releases/download/drivers/drivers.json")
                .arg(parts[0], parts[1]);
        }
    }
    return QStringLiteral("https://github.com/hireri/linux-keyboard-presets/releases/download/drivers/drivers.json");
}

}  // namespace

DriverReleaseInfo DefinitionFetcher::fetchDriverInfo(const QString &backend,
                                                     const QString &repoRawBaseUrl,
                                                     bool forceRefresh) {
    const QString key = backend.trimmed().toLower();
    if (key.isEmpty()) return {};

    const QString manifestPath = cacheRoot() + QStringLiteral("/drivers.json");
    QByteArray body;
    bool loadedFromCache = false;
    if (!forceRefresh && QFileInfo::exists(manifestPath)) {
        const qint64 ageSecs = QFileInfo(manifestPath).lastModified().secsTo(QDateTime::currentDateTime());
        if (ageSecs >= 0 && ageSecs < 6 * 3600) {
            QFile f(manifestPath);
            if (f.open(QIODevice::ReadOnly)) {
                body = f.readAll();
                loadedFromCache = !body.isEmpty();
            }
        }
    }
    if (!loadedFromCache) {
        const QString url = deriveDriversManifestUrl(repoRawBaseUrl);
        if (httpGet(url, body, 8000) && QJsonDocument::fromJson(body).isObject()) {
            writeAtomically(manifestPath, body);
        } else if (QFileInfo::exists(manifestPath)) {
            QFile f(manifestPath);
            if (f.open(QIODevice::ReadOnly)) body = f.readAll();
        }
    }
    if (body.isEmpty()) return {};

    const QJsonObject root = QJsonDocument::fromJson(body).object();
    const int protoVer = root.value(QStringLiteral("protocolVersion")).toInt(0);
    const QJsonObject drvObj = root.value(QStringLiteral("drivers")).toObject().value(key).toObject();
    const QString archKey = hostDriverArchKey();
    if (archKey.isEmpty()) return {};
    const QJsonObject archObj = drvObj.value(archKey).toObject();
    if (archObj.isEmpty()) return {};

    DriverReleaseInfo info;
    info.backend = key;
    info.filename = archObj.value(QStringLiteral("filename")).toString();
    info.url = archObj.value(QStringLiteral("url")).toString();
    info.sha256 = archObj.value(QStringLiteral("sha256")).toString().trimmed().toLower();
    info.size = archObj.value(QStringLiteral("size")).toInteger(0);
    info.protocolVersion = protoVer;
    return info;
}

QString DefinitionFetcher::downloadDriverBinary(const DriverReleaseInfo &info,
                                                QString *errorOut,
                                                const ProgressCallback &progressCb,
                                                const std::atomic<bool> *cancelFlag) {
    if (!info.valid()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid driver release metadata");
        return {};
    }
    if (info.protocolVersion != 1) {
        if (errorOut) *errorOut = QStringLiteral("Unsupported driver protocol version (%1)").arg(info.protocolVersion);
        return {};
    }

    // Origin guardrail: only allow HTTPS downloads from github.com/*/releases/download/drivers/
    const QUrl dlUrl(info.url);
    if (dlUrl.scheme() != QLatin1String("https") ||
        dlUrl.host() != QLatin1String("github.com") ||
        !dlUrl.path().contains(QLatin1String("/releases/download/drivers/lk-driver-"))) {
        if (errorOut) *errorOut = QStringLiteral("Rejected untrusted driver download URL: %1").arg(info.url);
        return {};
    }

    QByteArray data;
    if (!httpGet(info.url, data, 20000, progressCb, cancelFlag)) {
        if (cancelFlag && cancelFlag->load()) {
            if (errorOut) *errorOut = QStringLiteral("Download cancelled");
        } else if (errorOut) {
            *errorOut = QStringLiteral("Failed to download driver from %1").arg(info.url);
        }
        return {};
    }

    // Basic host-architecture executable header sanity check before trusting the payload
    if (!matchesHostBinaryHeader(data)) {
        if (errorOut) *errorOut = QStringLiteral("Downloaded file is not a valid %1 executable").arg(hostDriverArchKey());
        return {};
    }

    const QString actualSha = QString::fromLatin1(
        QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()).toLower();
    if (actualSha != info.sha256) {
        if (errorOut) {
            *errorOut = QStringLiteral("SHA-256 mismatch for %1 (expected %2, got %3)")
                .arg(info.backend, info.sha256.left(12), actualSha.left(12));
        }
        return {};
    }

#ifdef _WIN32
    const QString destPath = installedDriversDir() + QStringLiteral("/lk-driver-") + info.backend + QStringLiteral(".exe");
#else
    const QString destPath = installedDriversDir() + QStringLiteral("/lk-driver-") + info.backend;
#endif
    if (!writeAtomically(destPath, data)) {
        if (errorOut) *errorOut = QStringLiteral("Failed to write driver binary to %1").arg(destPath);
        return {};
    }
    QFile::setPermissions(destPath,
        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
        QFileDevice::ReadGroup | QFileDevice::ExeGroup |
        QFileDevice::ReadOther | QFileDevice::ExeOther);

    // Record user-approved SHA-256 so ProcessBackend re-verifies before every launch
    QSettings().setValue(QStringLiteral("drivers/approvedSha256/") + info.backend, actualSha);
    return destPath;
}

bool DefinitionFetcher::hasApprovedDriver(const QString &backend) {
    const QString key = backend.trimmed().toLower();
    if (key.isEmpty()) return false;
    const QString expected = QSettings().value(QStringLiteral("drivers/approvedSha256/") + key).toString().trimmed();
    return expected.size() == 64;
}

bool DefinitionFetcher::verifyApprovedDriver(const QString &backend, const QString &binaryPath) {
    const QString key = backend.trimmed().toLower();
    const QString expected = QSettings().value(QStringLiteral("drivers/approvedSha256/") + key).toString().trimmed().toLower();
    if (expected.size() != 64) return false;
    QFile f(binaryPath);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QCryptographicHash hasher(QCryptographicHash::Sha256);
    if (!hasher.addData(&f)) return false;
    const QString actual = QString::fromLatin1(hasher.result().toHex()).toLower();
    return actual == expected;
}

}  // namespace g70
