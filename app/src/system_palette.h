// Shared system theme palette resolution, color token parsing, and keyboard
// theme-sync configuration. Used by ThemeManager (GUI), Bridge (live sync),
// and the headless CLI / watch daemon as a single source of truth.
#pragma once

#include <QColor>
#include <QPalette>
#include <QString>
#include <QStringList>
#include <vector>

#include "keyboard_device.h"

namespace g70 {

struct SystemPalette {
    QColor accent{0x3d, 0xae, 0xe9};
    QColor secondary{0x3d, 0xae, 0xe9};
    QColor window{0x1e, 0x1e, 0x2e};
    QColor surface{0x18, 0x18, 0x25};
    QColor text{0xee, 0xee, 0xf2};
    QPalette qtPalette;
    bool hasQtPalette = false;
    bool isDark = true;
    QString source;
    QStringList watchedFiles;
};

struct ThemeSyncConfig {
    bool enabled = false;
    QString style = QStringLiteral("solid");          // "solid" | "two-tone" | "effect"
    QString effectName = QStringLiteral("Breathing"); // used when style == "effect"
    int brightness = 4;                               // 0..5 (clamped to device max)
    int speed = 3;                                    // 1..5 (clamped to device max)

    static ThemeSyncConfig load();
    void save() const;
};

// Pure file-based palette parsers shared with ThemeManager (no QApplication required).
QColor parseIniColor(const QVariant &val, const QColor &fallback = QColor());
bool loadQt6ctConfPalette(const QString &path, QPalette &out);
bool loadKdeColorsPalette(const QString &path, QPalette &out);

// Resolve the active desktop palette from qt6ct -> kdeglobals -> gtk.css.
// Safe to call headless (QCoreApplication) or from the GUI.
SystemPalette resolveSystemPalette();

// Parse a color token into RGB. Supports "#rrggbb", "rrggbb", and semantic tokens:
// "system", "system-accent", "accent", "system-secondary", "system-link",
// "system-bg", "system-window", "system-surface", "system-text".
bool resolveColorToken(const QString &token, const SystemPalette &palette, Rgb &out);

inline Rgb toRgb(const QColor &c) {
    return {uint8_t(c.red()), uint8_t(c.green()), uint8_t(c.blue())};
}

inline QString toHexString(const Rgb &c) {
    return QStringLiteral("#%1%2%3")
        .arg(c.r, 2, 16, QLatin1Char('0'))
        .arg(c.g, 2, 16, QLatin1Char('0'))
        .arg(c.b, 2, 16, QLatin1Char('0'));
}

// Build a two-tone per-key color map: `alphaColor` on standard keys and
// `modColor` on modifiers, function row, arrows, and wide special keys.
std::vector<Rgb> buildTwoToneColors(const std::vector<KeySpec> &layout,
                                    Rgb alphaColor, Rgb modColor);

// Compute a harmonious secondary color for two-tone mode when the desktop
// palette's secondary/link color is identical to its primary accent.
Rgb deriveSecondaryColor(const SystemPalette &palette);

// Find an effect ID by case-insensitive name or numeric ID. Returns -1 if not found.
int findEffectId(const std::vector<EffectSpec> &effects, const QString &nameOrId);

struct AppliedLightingState {
    QString deviceId;
    QString mode;  // "perkey" or "effects"
    std::vector<Rgb> perKeyColors;
    int effectId = -1;
    Rgb effectColor{255, 255, 255};
    int brightness = 4;
    int speed = 3;
    int direction = 0;
    bool colorful = false;
};

// Runtime IPC state file written by CLI commands so a running GUI updates live.
QString externalLightingStatePath();
void publishExternalLightingState(const AppliedLightingState &state);

// Apply a ThemeSyncConfig + SystemPalette to a connected backend.
// Returns a short human-readable summary of what was applied.
QString applyThemeSyncToBackend(KeyboardBackend &backend,
                                const ThemeSyncConfig &config,
                                const SystemPalette &palette,
                                std::vector<Rgb> *outPerKeyColors = nullptr,
                                AppliedLightingState *outState = nullptr,
                                bool publishExternal = false);

}  // namespace g70
