#include "device_discovery.h"

#include "art_pack.h"
#include "backend_process.h"
#include "backend_via.h"
#include "definition_fetcher.h"
#include "preset_loader.h"

#include <QSettings>
#include <hidapi/hidapi.h>

#include <set>
#include <string>

namespace g70 {

namespace {

QString formatDeviceId(uint16_t vid, uint16_t pid) {
    return QStringLiteral("%1_%2")
        .arg(vid, 4, 16, QLatin1Char('0'))
        .arg(pid, 4, 16, QLatin1Char('0'))
        .toLower();
}

std::string normalizeDeviceFilter(const QString &filter) {
    QString normalized = filter.trimmed().toLower();
    normalized.replace(QLatin1Char(':'), QLatin1Char('_'));
    return normalized.toStdString();
}

std::set<std::string> enumeratePluggedHidIds() {
    hid_init();
    hid_device_info *head = hid_enumerate(0, 0);
    std::set<std::string> ids;
    for (hid_device_info *dev = head; dev; dev = dev->next) {
        if (dev->vendor_id == 0 && dev->product_id == 0) continue;
        ids.insert(formatDeviceId(dev->vendor_id, dev->product_id).toStdString());
    }
    if (head) hid_free_enumeration(head);
    return ids;
}

}  // namespace

std::unique_ptr<KeyboardBackend> discoverHeadlessBackend(const QString &deviceIdFilter) {
    QSettings settings(QStringLiteral("linux-keyboards"), QStringLiteral("Linux Keyboards"));
    const QString customPresetsDir = settings.value(QStringLiteral("presets/customDir"), QString()).toString();
    const QStringList presetRoots = {
        ArtPack::keyboardsDir(customPresetsDir),
        DefinitionFetcher::cachedPresetsDir(),
    };

    const std::string filterId = normalizeDeviceFilter(deviceIdFilter);
    const std::set<std::string> pluggedIds = enumeratePluggedHidIds();

    for (const std::string &id : pluggedIds) {
        if (!filterId.empty() && id != filterId) continue;

        BoardPreset preset;
        if (!PresetLoader::loadById(id, preset, customPresetsDir)) continue;
        if (preset.backend.empty() || preset.backend == "via") continue;
        if (ProcessBackend::findDriverBinary(preset.backend).isEmpty()) continue;

        auto backend = std::make_unique<ProcessBackend>(preset.backend);
        backend->setPresetsContext(preset.presetDir, presetRoots);
        if (backend->probe()) {
            return backend;
        }
    }

    auto via = std::make_unique<ViaBackend>();
    if (via->probe()) {
        if (filterId.empty() || via->info().id == filterId) {
            return via;
        }
    }

    return nullptr;
}

bool isHidDevicePlugged(const std::string &deviceId) {
    if (deviceId.empty()) return false;
    const std::set<std::string> pluggedIds = enumeratePluggedHidIds();
    return pluggedIds.count(deviceId) > 0;
}

}  // namespace g70
