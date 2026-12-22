// Download-once runtime fetcher & local cache for upstream keyboard definitions:
//   - VIA v3/v2 definitions (usevia.app/definitions/v3/<dec>.json)
//   - Remote linux-keyboard-presets (manifest.json, layout.json, art_*.png, keyrects.json)
//
// Files are cached under ~/.cache/linux-keyboards/ so each keyboard is downloaded once
// and never re-fetched on subsequent launches unless explicitly refreshed.
#pragma once

#include <QString>
#include <cstdint>
#include <string>

namespace g70 {

class DefinitionFetcher {
public:
    static QString cacheRoot();
    static QString cachedViaDir();
    static QString cachedPresetsDir();

    // Returns local file path to cached VIA JSON for (vid, pid), downloading once from
    // usevia.app if not yet cached. Returns empty QString if unavailable/offline.
    static QString fetchViaDefinition(uint16_t vid, uint16_t pid, bool forceRefresh = false);

    // Downloads a preset folder (manifest.json + optional layout.json, via.json, art pack)
    // from a raw GitHub / HTTP base URL into cachedPresetsDir()/<deviceId>/ once.
    // Returns the local preset directory on success, or empty QString if not found.
    static QString fetchRemotePreset(const std::string &deviceId,
                                     const QString &repoRawBaseUrl,
                                     bool forceRefresh = false);

    // Downloads and caches the remote presets index.json (returns raw JSON bytes or empty).
    static QByteArray fetchRemoteIndex(const QString &repoRawBaseUrl, bool forceRefresh = false);
};

}  // namespace g70
