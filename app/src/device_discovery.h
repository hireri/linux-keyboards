// Unified keyboard discovery shared by both the GUI Bridge and the headless CLI/watch daemon.
// Resolves plugged USB HID devices against local presets, optional remote index.json,
// and Logitech wireless receivers, then probes ProcessBackend drivers and falls back to ViaBackend.
#pragma once

#include <QString>
#include <QStringList>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "keyboard_device.h"

namespace g70 {

struct DiscoveredCandidate {
    std::string deviceId;       // lowercase "<vid>_<pid>"
    std::string backend;        // external driver name (non-empty, never "via")
    QString boardName;
    QString presetDir;
    QString previewImageUrl;
};

// Returns lowercase "<vid>_<pid>" for all currently plugged USB HID devices.
std::set<std::string> enumeratePluggedHidIds();

// Returns true if `deviceId` is a known Logitech Unifying / Nano / Lightspeed / Bolt receiver.
bool isLogitechReceiverId(const std::string &deviceId);

// Resolves plugged USB HID devices into external-driver candidates (excluding built-in "via").
// If `presetsRepoUrl` is non-empty, consults the cached remote index.json for boards without
// local presets yet.
std::vector<DiscoveredCandidate> discoverBackendCandidates(
    const QString &customPresetsDir = QString(),
    const QString &presetsRepoUrl = QString(),
    const QString &deviceIdFilter = QString());

// Discover and connect to a supported keyboard without any GUI dependencies.
// If `deviceIdFilter` is non-empty (e.g. "05ac_024f" or "05ac:024f"), only a
// matching board is returned. Returns nullptr if no supported board is found.
std::unique_ptr<KeyboardBackend> discoverHeadlessBackend(const QString &deviceIdFilter = QString());

// Lightweight USB presence check via hid_enumerate() — sends zero HID packets.
bool isHidDevicePlugged(const std::string &deviceId);

}  // namespace g70
