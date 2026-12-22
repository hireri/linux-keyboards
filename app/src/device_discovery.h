// Lightweight headless keyboard discovery shared by the CLI and watch daemon.
// Probes external ProcessBackend drivers (via PresetLoader) and falls back to ViaBackend.
#pragma once

#include <QString>
#include <memory>
#include <string>

#include "keyboard_device.h"

namespace g70 {

// Discover and connect to a supported keyboard without any GUI dependencies.
// If `deviceIdFilter` is non-empty (e.g. "05ac_024f" or "05ac:024f"), only a
// matching board is returned. Returns nullptr if no supported board is found.
std::unique_ptr<KeyboardBackend> discoverHeadlessBackend(const QString &deviceIdFilter = QString());

// Lightweight USB presence check via hid_enumerate() — sends zero HID packets.
bool isHidDevicePlugged(const std::string &deviceId);

}  // namespace g70
