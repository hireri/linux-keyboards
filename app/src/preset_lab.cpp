#include "preset_lab.h"

#include "definition_fetcher.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

namespace g70 {

namespace {

QString normalizeHex4(const QString &raw) {
    QString s = raw.trimmed().toLower();
    if (s.startsWith(QStringLiteral("0x"))) s = s.mid(2);
    bool ok = false;
    const uint val = s.toUInt(&ok, 16);
    if (!ok) return {};
    return QStringLiteral("%1").arg(val & 0xFFFFu, 4, 16, QLatin1Char('0'));
}

bool copyOverwrite(const QString &src, const QString &dst) {
    if (src.isEmpty() || !QFileInfo::exists(src)) return false;
    if (QFileInfo(src).canonicalFilePath() == QFileInfo(dst).canonicalFilePath()) return true;
    QFile::remove(dst);
    return QFile::copy(src, dst);
}

QProcessEnvironment sanitizedBuildEnvironment() {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString appImageDir = env.value(QStringLiteral("APPDIR"));
    if (appImageDir.isEmpty()) return env;

    const QString ld = env.value(QStringLiteral("LD_LIBRARY_PATH"));
    if (!ld.isEmpty()) {
        QStringList kept;
        for (const QString &p : ld.split(QLatin1Char(':'), Qt::SkipEmptyParts)) {
            if (!p.startsWith(appImageDir)) kept << p;
        }
        if (kept.isEmpty()) env.remove(QStringLiteral("LD_LIBRARY_PATH"));
        else env.insert(QStringLiteral("LD_LIBRARY_PATH"), kept.join(QLatin1Char(':')));
    }
    env.remove(QStringLiteral("QT_PLUGIN_PATH"));
    env.remove(QStringLiteral("QML2_IMPORT_PATH"));
    env.remove(QStringLiteral("QML_IMPORT_PATH"));
    env.remove(QStringLiteral("PYTHONHOME"));
    env.remove(QStringLiteral("PYTHONPATH"));
    return env;
}

}  // namespace

PresetLabService::PresetLabService(QObject *parent) : QObject(parent) {}

QString PresetLabService::urlToLocalPath(const QString &urlOrPath) {
    const QString s = urlOrPath.trimmed();
    if (s.startsWith(QStringLiteral("file://"))) {
        return QUrl(s).toLocalFile();
    }
    return s;
}

QVariantMap PresetLabService::scanSourceFolder(const QString &folderUrlOrPath) {
    QVariantMap found;
    const QString dirPath = urlToLocalPath(folderUrlOrPath);
    QDir dir(dirPath);
    if (!dir.exists()) return found;

    auto findFirst = [&](const QStringList &candidates) -> QString {
        for (const QString &c : candidates) {
            if (dir.exists(c)) return dir.filePath(c);
            QDir sub(dir.filePath(QStringLiteral("source")));
            if (sub.exists(c)) return sub.filePath(c);
        }
        return {};
    };

    const QString base = findFirst({QStringLiteral("base.png"), QStringLiteral("art_base.png")});
    const QString keys = findFirst({QStringLiteral("keys.png")});
    const QString idmap = findFirst({QStringLiteral("idmap.png")});
    const QString glow = findFirst({QStringLiteral("glow.png")});
    const QString normal = findFirst({QStringLiteral("normal.png")});
    const QString mask = findFirst({QStringLiteral("mask.png"), QStringLiteral("mask.jpeg"), QStringLiteral("mask.jpg")});
    const QString via = findFirst({QStringLiteral("via.json")});

    if (!base.isEmpty()) found[QStringLiteral("base")] = base;
    if (!keys.isEmpty()) found[QStringLiteral("keys")] = keys;
    if (!idmap.isEmpty()) found[QStringLiteral("idmap")] = idmap;
    if (!glow.isEmpty()) found[QStringLiteral("glow")] = glow;
    if (!normal.isEmpty()) found[QStringLiteral("normal")] = normal;
    if (!mask.isEmpty()) found[QStringLiteral("mask")] = mask;
    if (!via.isEmpty()) found[QStringLiteral("viaJson")] = via;

    if (dir.exists(QStringLiteral("manifest.json"))) {
        QFile mf(dir.filePath(QStringLiteral("manifest.json")));
        if (mf.open(QIODevice::ReadOnly)) {
            found[QStringLiteral("manifest")] = QJsonDocument::fromJson(mf.readAll()).object().toVariantMap();
        }
    }
    return found;
}

QVariantMap PresetLabService::parseViaJson(const QString &fileUrlOrPath) {
    QVariantMap out;
    const QString path = urlToLocalPath(fileUrlOrPath);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;

    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    if (root.isEmpty()) return out;

    out[QStringLiteral("valid")] = true;
    if (root.contains(QStringLiteral("name")))
        out[QStringLiteral("name")] = root.value(QStringLiteral("name")).toString().trimmed();
    if (root.contains(QStringLiteral("vendorId")))
        out[QStringLiteral("vendorId")] = root.value(QStringLiteral("vendorId")).toString().trimmed();
    if (root.contains(QStringLiteral("productId")))
        out[QStringLiteral("productId")] = root.value(QStringLiteral("productId")).toString().trimmed();

    int visualRows = 0;
    int keyCount = 0;
    bool hasEncoder = false;
    const QJsonArray keymap = root.value(QStringLiteral("layouts")).toObject()
                                  .value(QStringLiteral("keymap")).toArray();
    for (const QJsonValue &rowVal : keymap) {
        if (!rowVal.isArray()) continue;
        int rowKeys = 0;
        for (const QJsonValue &item : rowVal.toArray()) {
            if (!item.isString()) continue;
            const QString s = item.toString().trimmed();
            if (s.startsWith(QLatin1Char('e')) && s.size() >= 2 && s[1].isDigit()) {
                hasEncoder = true;
                continue;
            }
            const QStringList lines = s.split(QLatin1Char('\n'));
            if (lines.size() >= 4) {
                const QString opt = lines[3].trimmed();
                const QStringList parts = opt.split(QLatin1Char(','));
                if (parts.size() == 2 && parts[1].toInt() > 0) continue;
            }
            ++rowKeys;
        }
        if (rowKeys > 0) {
            ++visualRows;
            keyCount += rowKeys;
        }
    }

    const int matrixRows = root.value(QStringLiteral("matrix")).toObject().value(QStringLiteral("rows")).toInt(0);
    if (visualRows > 0) out[QStringLiteral("rows")] = visualRows;
    else if (matrixRows > 0) out[QStringLiteral("rows")] = matrixRows;

    if (keyCount > 0) {
        QString sizeHint;
        if (keyCount <= 52) sizeHint = QStringLiteral("40%");
        else if (keyCount <= 64) sizeHint = QStringLiteral("60%");
        else if (keyCount <= 72) sizeHint = QStringLiteral("65%");
        else if (keyCount <= 86) sizeHint = QStringLiteral("75%");
        else if (keyCount <= 92) sizeHint = QStringLiteral("TKL");
        else sizeHint = QStringLiteral("Full-size");
        out[QStringLiteral("keyCount")] = keyCount;
        out[QStringLiteral("layoutHint")] = QStringLiteral("%1 (%2 keys)").arg(sizeHint).arg(keyCount);
    }
    out[QStringLiteral("hasEncoder")] = hasEncoder;
    return out;
}

QVariantList PresetLabService::installedPresets(const QString &keyboardsDir) {
    QVariantList list;
    QSet<QString> seen;

    const QString cachedRoot = DefinitionFetcher::cachedPresetsDir();

    auto scanRoot = [&](const QString &rootPath, bool isLocal, bool isCached) {
        QDir root(rootPath);
        if (!root.exists()) return;

        const QStringList dirs = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QString &entry : dirs) {
            const QString dirPath = root.filePath(entry);
            QDir d(dirPath);
            const QString manifestPath = d.filePath(QStringLiteral("manifest.json"));
            const QString artBasePath = d.filePath(QStringLiteral("art_base.png"));
            if (!QFileInfo::exists(manifestPath) && !QFileInfo::exists(artBasePath)) continue;

            QJsonObject m;
            QFile mf(manifestPath);
            if (mf.open(QIODevice::ReadOnly)) {
                m = QJsonDocument::fromJson(mf.readAll()).object();
            }

            const QString id = m.value(QStringLiteral("id")).toString(entry).trimmed().toLower();
            if (seen.contains(id)) continue;
            seen.insert(id);

            const bool isDownloaded = isCached || QFileInfo::exists(d.filePath(QStringLiteral(".online")));

            QVariantMap item;
            item[QStringLiteral("id")] = id;
            item[QStringLiteral("name")] = m.value(QStringLiteral("name")).toString(id);
            item[QStringLiteral("vendorId")] = m.value(QStringLiteral("vendorId")).toString();
            item[QStringLiteral("productId")] = m.value(QStringLiteral("productId")).toString();
            item[QStringLiteral("backend")] = m.value(QStringLiteral("backend")).toString(QStringLiteral("via"));
            item[QStringLiteral("rows")] = m.value(QStringLiteral("rows")).toInt(id == QLatin1String("05ac_024f") ? 6 : 5);
            item[QStringLiteral("keys")] = m.value(QStringLiteral("keys")).toInt(0);
            item[QStringLiteral("ledOrientation")] = m.value(QStringLiteral("ledOrientation")).toString(QStringLiteral("south"));
            item[QStringLiteral("dir")] = dirPath;
            item[QStringLiteral("isLocalOverride")] = isLocal;
            item[QStringLiteral("isCachedOnline")] = isDownloaded;
            item[QStringLiteral("overridesRepo")] = false;
            item[QStringLiteral("baseImage")] = QFileInfo::exists(artBasePath) ? artBasePath : QString();
            item[QStringLiteral("viaJson")] = QFileInfo::exists(d.filePath(QStringLiteral("via.json")))
                                            ? d.filePath(QStringLiteral("via.json")) : QString();
            item[QStringLiteral("layoutJson")] = QFileInfo::exists(d.filePath(QStringLiteral("layout.json")))
                                               ? d.filePath(QStringLiteral("layout.json")) : QString();
            item[QStringLiteral("specs")] = m.value(QStringLiteral("specs")).toObject().toVariantMap();

            QVariantMap src;
            QDir sdir(d.filePath(QStringLiteral("source")));
            auto pick = [&](const char *k, const QString &f) {
                if (sdir.exists(f)) src[QString::fromLatin1(k)] = sdir.filePath(f);
            };
            pick("base", QStringLiteral("base.png"));
            pick("idmap", QStringLiteral("idmap.png"));
            pick("glow", QStringLiteral("glow.png"));
            pick("normal", QStringLiteral("normal.png"));
            item[QStringLiteral("source")] = src;

            list.push_back(item);
        }
    };

    scanRoot(keyboardsDir, true, false);
    scanRoot(cachedRoot, false, true);
    return list;
}

QVariantList PresetLabService::installedDrivers() {
    QVariantList list;
    const QDir driversDir(DefinitionFetcher::installedDriversDir());
    if (!driversDir.exists()) return list;

    const QString prefix = QStringLiteral("lk-driver-");
    const QFileInfoList entries = driversDir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &fileInfo : entries) {
        const QString fileName = fileInfo.fileName();
        if (!fileName.startsWith(prefix) || fileName.endsWith(QStringLiteral(".tmp"))) continue;

        QString backend = fileName.mid(prefix.size());
        if (backend.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
            backend.chop(4);
        }
        const QString approvedSha = QSettings()
            .value(QStringLiteral("drivers/approvedSha256/") + backend)
            .toString();

        QVariantMap item;
        item[QStringLiteral("backend")] = backend;
        item[QStringLiteral("filename")] = fileName;
        item[QStringLiteral("path")] = fileInfo.absoluteFilePath();
        item[QStringLiteral("sizeBytes")] = fileInfo.size();
        item[QStringLiteral("sha256")] = approvedSha;
        list.push_back(item);
    }
    return list;
}

void PresetLabService::compilePreset(const QVariantMap &spec, const QString &keyboardsDir) {
    if (buildProc_ && buildProc_->state() != QProcess::NotRunning) {
        emit buildLog(QStringLiteral("A build is already running…"));
        return;
    }

    const QString vidHex = normalizeHex4(spec.value(QStringLiteral("vendorId")).toString());
    const QString pidHex = normalizeHex4(spec.value(QStringLiteral("productId")).toString());
    if (vidHex.isEmpty() || pidHex.isEmpty()) {
        emit buildFinished(false, {}, {}, QStringLiteral("Invalid USB Vendor ID or Product ID (use 4-digit hex, e.g. 0x3434)"));
        return;
    }

    const QString devId = vidHex + QLatin1Char('_') + pidHex;
    const QString name = spec.value(QStringLiteral("name")).toString().trimmed();
    const QString backend = spec.value(QStringLiteral("backend"), QStringLiteral("via")).toString().trimmed();
    const int rows = std::clamp(spec.value(QStringLiteral("rows"), 5).toInt(), 1, 12);
    const int width = std::clamp(spec.value(QStringLiteral("width"), 1596).toInt(), 400, 3200);

    const QString presetDir = keyboardsDir + QLatin1Char('/') + devId;
    const QString srcDir = presetDir + QStringLiteral("/source");
    QDir().mkpath(srcDir);

    emit buildLog(QStringLiteral("Preparing preset %1 in %2").arg(devId, presetDir));

    struct LayerDef { const char *key; const char *file; bool required; };
    const LayerDef layers[] = {
        {"base", "base.png", true},
        {"idmap", "idmap.png", true},
        {"keys", "keys.png", false},
        {"glow", "glow.png", false},
        {"normal", "normal.png", false},
        {"mask", "mask.png", false},
    };

    for (const auto &l : layers) {
        const QString srcPath = urlToLocalPath(spec.value(QString::fromLatin1(l.key)).toString());
        const QString dstPath = srcDir + QLatin1Char('/') + QString::fromLatin1(l.file);
        if (srcPath.isEmpty()) {
            if (l.required) {
                emit buildFinished(false, devId, presetDir,
                    QStringLiteral("Missing required layer: %1").arg(QString::fromLatin1(l.file)));
                return;
            }
            QFile::remove(dstPath);
            continue;
        }
        if (!copyOverwrite(srcPath, dstPath)) {
            emit buildFinished(false, devId, presetDir, QStringLiteral("Could not copy %1").arg(srcPath));
            return;
        }
    }

    const QString viaSrc = urlToLocalPath(spec.value(QStringLiteral("viaJson")).toString());
    if (!viaSrc.isEmpty()) {
        copyOverwrite(viaSrc, presetDir + QStringLiteral("/via.json"));
        emit buildLog(QStringLiteral("Copied via.json"));
    }

    QJsonObject manifest;
    const QStringList baseCandidates = {
        presetDir,
        DefinitionFetcher::cachedPresetsDir() + QLatin1Char('/') + devId,
    };
    QFile::remove(presetDir + QStringLiteral("/.online"));
    for (const QString &cand : baseCandidates) {
        if (manifest.isEmpty()) {
            QFile existingMf(cand + QStringLiteral("/manifest.json"));
            if (existingMf.open(QIODevice::ReadOnly)) {
                manifest = QJsonDocument::fromJson(existingMf.readAll()).object();
            }
        }
        const QString candLayout = cand + QStringLiteral("/layout.json");
        const QString dstLayout = presetDir + QStringLiteral("/layout.json");
        if (!QFileInfo::exists(dstLayout) && QFileInfo::exists(candLayout)) {
            copyOverwrite(candLayout, dstLayout);
            emit buildLog(QStringLiteral("Preserved layout.json from preset"));
        }
    }

    manifest[QStringLiteral("id")] = devId;
    manifest[QStringLiteral("name")] = name.isEmpty() ? devId : name;
    manifest[QStringLiteral("vendorId")] = QStringLiteral("0x") + vidHex;
    manifest[QStringLiteral("productId")] = QStringLiteral("0x") + pidHex;
    manifest[QStringLiteral("backend")] = backend;
    manifest[QStringLiteral("rows")] = rows;
    manifest[QStringLiteral("width")] = width;
    if (!manifest.contains(QStringLiteral("height"))) manifest[QStringLiteral("height")] = 0;
    const QString ledOri = spec.value(QStringLiteral("ledOrientation"), QStringLiteral("south")).toString().trimmed();
    if (!ledOri.isEmpty()) manifest[QStringLiteral("ledOrientation")] = ledOri;

    const QVariantMap specsMap = spec.value(QStringLiteral("specs")).toMap();
    QJsonObject specsObj;
    for (auto it = specsMap.begin(); it != specsMap.end(); ++it) {
        const QString v = it.value().toString().trimmed();
        if (!v.isEmpty()) specsObj[it.key()] = v;
    }
    if (!specsObj.isEmpty()) manifest[QStringLiteral("specs")] = specsObj;

    {
        QFile mf(presetDir + QStringLiteral("/manifest.json"));
        if (!mf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            emit buildFinished(false, devId, presetDir, QStringLiteral("Failed to write manifest.json"));
            return;
        }
        mf.write(QJsonDocument(manifest).toJson(QJsonDocument::Indented));
    }

    const QString scriptPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                             + QStringLiteral("/linux-keyboards-build_art.py");
    {
        QFile res(QStringLiteral(":/resources/build_art.py"));
        if (!res.open(QIODevice::ReadOnly)) {
            emit buildFinished(false, devId, presetDir, QStringLiteral("Bundled build_art.py resource missing"));
            return;
        }
        QFile out(scriptPath);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            emit buildFinished(false, devId, presetDir, QStringLiteral("Could not write temporary build_art.py"));
            return;
        }
        out.write(res.readAll());
    }

    buildingDeviceId_ = devId;
    buildingPresetDir_ = presetDir;

    if (!buildProc_) {
        buildProc_ = new QProcess(this);
        buildProc_->setProcessChannelMode(QProcess::MergedChannels);
        connect(buildProc_, &QProcess::readyReadStandardOutput, this, [this] {
            const QString chunk = QString::fromUtf8(buildProc_->readAllStandardOutput());
            for (const QString &line : chunk.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                emit buildLog(line);
            }
        });
        connect(buildProc_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus st) {
                    const QString rem = QString::fromUtf8(buildProc_->readAllStandardOutput()).trimmed();
                    if (!rem.isEmpty()) emit buildLog(rem);
                    const bool ok = (st == QProcess::NormalExit && code == 0);
                    if (ok) {
                        emit buildFinished(true, buildingDeviceId_, buildingPresetDir_,
                                           QStringLiteral("Compiled & installed %1").arg(buildingDeviceId_));
                    } else {
                        emit buildFinished(false, buildingDeviceId_, buildingPresetDir_,
                                           QStringLiteral("build_art.py failed (exit %1). Ensure python3, pillow, numpy, and scipy are installed.").arg(code));
                    }
                });
    }

    buildProc_->setProcessEnvironment(sanitizedBuildEnvironment());
    emit buildLog(QStringLiteral("Running python3 build_art.py %1 …").arg(presetDir));
    buildProc_->start(QStringLiteral("python3"), {scriptPath, presetDir});
}

QString PresetLabService::exportPresetForPr(const QString &deviceId,
                                            const QString &keyboardsDir,
                                            const QString &destFolderUrlOrPath,
                                            bool includeSource) {
    const QString id = deviceId.trimmed().toLower();
    QString srcDir = keyboardsDir + QLatin1Char('/') + id;
    if (!QFileInfo::exists(srcDir + QStringLiteral("/manifest.json"))) {
        const QString cached = DefinitionFetcher::cachedPresetsDir() + QLatin1Char('/') + id;
        if (QFileInfo::exists(cached + QStringLiteral("/manifest.json"))) {
            srcDir = cached;
        }
    }
    const QString destRoot = urlToLocalPath(destFolderUrlOrPath);
    if (id.isEmpty() || destRoot.isEmpty() || !QFileInfo::exists(srcDir + QStringLiteral("/manifest.json"))) {
        return {};
    }

    const bool isRepoClone = QDir(destRoot).exists(QStringLiteral("keyboards"))
                          || QFileInfo::exists(destRoot + QStringLiteral("/index.json"));
    const QString targetDir = isRepoClone
                            ? (destRoot + QStringLiteral("/keyboards/") + id)
                            : (destRoot + QLatin1Char('/') + id);
    QDir().mkpath(targetDir);

    const QStringList runtimeFiles = {
        QStringLiteral("manifest.json"),
        QStringLiteral("layout.json"),
        QStringLiteral("art_base.png"),
        QStringLiteral("art_slot.png"),
        QStringLiteral("art_glow.png"),
        QStringLiteral("art_normal.png"),
        QStringLiteral("keyrects.json"),
        QStringLiteral("via.json")
    };
    for (const QString &f : runtimeFiles) {
        const QString s = srcDir + QLatin1Char('/') + f;
        if (QFileInfo::exists(s)) {
            copyOverwrite(s, targetDir + QLatin1Char('/') + f);
        }
    }

    if (includeSource) {
        const QDir srcSub(srcDir + QStringLiteral("/source"));
        if (srcSub.exists()) {
            const QString dstSub = targetDir + QStringLiteral("/source");
            QDir().mkpath(dstSub);
            for (const QFileInfo &fi : srcSub.entryInfoList(QDir::Files | QDir::NoDotAndDotDot)) {
                copyOverwrite(fi.absoluteFilePath(), dstSub + QLatin1Char('/') + fi.fileName());
            }
        }
    }

    const QString indexPath = destRoot + QStringLiteral("/index.json");
    if (QFileInfo::exists(indexPath)) {
        QFile mf(targetDir + QStringLiteral("/manifest.json"));
        QFile idxf(indexPath);
        if (mf.open(QIODevice::ReadOnly) && idxf.open(QIODevice::ReadOnly)) {
            const QJsonObject mObj = QJsonDocument::fromJson(mf.readAll()).object();
            QJsonObject idxRoot = QJsonDocument::fromJson(idxf.readAll()).object();
            idxf.close();
            if (!mObj.isEmpty() && !idxRoot.isEmpty()) {
                QJsonObject entry;
                entry.insert(QStringLiteral("id"), id);
                entry.insert(QStringLiteral("name"), mObj.value(QStringLiteral("name")).toString(id));
                entry.insert(QStringLiteral("vendorId"), mObj.value(QStringLiteral("vendorId")).toString());
                entry.insert(QStringLiteral("productId"), mObj.value(QStringLiteral("productId")).toString());
                entry.insert(QStringLiteral("backend"), mObj.value(QStringLiteral("backend")).toString(QStringLiteral("via")));
                entry.insert(QStringLiteral("path"), QStringLiteral("keyboards/") + id);
                entry.insert(QStringLiteral("hasArtPack"),
                             QFileInfo::exists(targetDir + QStringLiteral("/art_base.png")) &&
                             QFileInfo::exists(targetDir + QStringLiteral("/art_slot.png")) &&
                             QFileInfo::exists(targetDir + QStringLiteral("/art_glow.png")) &&
                             QFileInfo::exists(targetDir + QStringLiteral("/art_normal.png")) &&
                             QFileInfo::exists(targetDir + QStringLiteral("/keyrects.json")));
                entry.insert(QStringLiteral("hasViaJson"),
                             QFileInfo::exists(targetDir + QStringLiteral("/via.json")));
                entry.insert(QStringLiteral("hasLayoutJson"),
                             QFileInfo::exists(targetDir + QStringLiteral("/layout.json")));

                QJsonArray kbs = idxRoot.value(QStringLiteral("keyboards")).toArray();
                bool replaced = false;
                for (int i = 0; i < kbs.size(); ++i) {
                    if (kbs[i].toObject().value(QStringLiteral("id")).toString().toLower() == id) {
                        kbs[i] = entry;
                        replaced = true;
                        break;
                    }
                }
                if (!replaced) kbs.append(entry);
                idxRoot.insert(QStringLiteral("keyboards"), kbs);

                QFile outIdx(indexPath);
                if (outIdx.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    outIdx.write(QJsonDocument(idxRoot).toJson(QJsonDocument::Indented));
                    outIdx.close();
                }
            }
        }
    }

    return targetDir;
}

}  // namespace g70
