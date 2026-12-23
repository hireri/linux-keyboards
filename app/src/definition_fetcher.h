// Download-once runtime fetcher & local cache for upstream keyboard definitions:
//   - VIA v3/v2 definitions (usevia.app/definitions/v3/<dec>.json)
//   - Remote linux-keyboard-presets (manifest.json, layout.json, art_*.png, keyrects.json)
//
// Files are cached under ~/.cache/linux-keyboards/ so each keyboard is downloaded once
// and never re-fetched on subsequent launches unless explicitly refreshed.
#pragma once

#include <QString>
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace g70 {

struct DriverReleaseInfo {
    QString backend;
    QString filename;
    QString url;
    QString sha256;
    qint64 size = 0;
    int protocolVersion = 0;
    bool valid() const { return !backend.isEmpty() && !url.isEmpty() && sha256.size() == 64; }
};

class DefinitionFetcher {
public:
    static QString cacheRoot();
    static QString cachedViaDir();
    static QString cachedPresetsDir();
    static QString installedDriversDir();
    static QString cachedDriversDir();

    // Returns local file path to cached VIA JSON for (vid, pid), downloading once from
    // usevia.app if not yet cached. Returns empty QString if unavailable/offline.
    static QString fetchViaDefinition(uint16_t vid, uint16_t pid, bool forceRefresh = false);

    using ProgressCallback = std::function<void(qint64 received, qint64 total)>;

    // Downloads a preset folder (manifest.json + optional layout.json, via.json, art pack)
    // from a raw GitHub / HTTP base URL into `destRoot/<deviceId>/` (defaults to ArtPack::keyboardsDir()).
    // Returns the local preset directory on success, or empty QString if not found.
    static QString fetchRemotePreset(const std::string &deviceId,
                                     const QString &repoRawBaseUrl,
                                     bool forceRefresh = false,
                                     const QString &destRoot = {},
                                     const ProgressCallback &progressCb = {});

    // Downloads and caches the remote presets index.json (returns raw JSON bytes or empty).
    static QByteArray fetchRemoteIndex(const QString &repoRawBaseUrl, bool forceRefresh = false);

    // Fetches drivers.json from the presets repo's rolling `drivers` release and looks up `backend`.
    static DriverReleaseInfo fetchDriverInfo(const QString &backend,
                                             const QString &repoRawBaseUrl,
                                             bool forceRefresh = false);

    // Downloads a driver binary, verifies HTTPS origin, host binary header, and SHA-256
    // against info.sha256, records the approved hash, chmods +x, and installs into installedDriversDir().
    static QString downloadDriverBinary(const DriverReleaseInfo &info,
                                        QString *errorOut = nullptr,
                                        const ProgressCallback &progressCb = {},
                                        const std::atomic<bool> *cancelFlag = nullptr);

    // Returns true if a user-approved SHA-256 hash is recorded for `backend` in QSettings.
    static bool hasApprovedDriver(const QString &backend);

    // Re-verifies a downloaded driver binary's SHA-256 against the user-approved hash stored in QSettings.
    static bool verifyApprovedDriver(const QString &backend, const QString &binaryPath);
};

}  // namespace g70
