#include "cli.h"

#include "device_discovery.h"
#include "system_palette.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSocketNotifier>
#include <QStringList>
#include <QTimer>

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <memory>
#include <optional>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace g70 {

namespace {

constexpr int kWatchDebounceMs = 450;
constexpr int kReconnectPollMs = 4000;

#ifdef _WIN32
QCoreApplication *gWatchApp = nullptr;

BOOL WINAPI handleWindowsCtrl(DWORD ctrlType) {
    if (ctrlType == CTRL_C_EVENT || ctrlType == CTRL_BREAK_EVENT || ctrlType == CTRL_CLOSE_EVENT) {
        if (gWatchApp) {
            QMetaObject::invokeMethod(gWatchApp, &QCoreApplication::quit, Qt::QueuedConnection);
        }
        return TRUE;
    }
    return FALSE;
}
#else
int gSignalPipe[2] = {-1, -1};

void handleTerminationSignal(int) {
    if (gSignalPipe[1] >= 0) {
        const char byte = 1;
        const ssize_t written = ::write(gSignalPipe[1], &byte, 1);
        (void)written;
    }
}
#endif

void printOut(const QString &text) {
    std::fputs(text.toUtf8().constData(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

void printErr(const QString &text) {
    std::fputs(text.toUtf8().constData(), stderr);
    std::fputc('\n', stderr);
    std::fflush(stderr);
}

void printUsage() {
    printOut(QStringLiteral(
        "Usage: linux-keyboards [command] [options]\n"
        "\n"
        "Run without arguments to launch the graphical studio.\n"
        "\n"
        "Commands:\n"
        "  sync                Apply current system theme to the keyboard (uses saved sync settings)\n"
        "  watch               Stay running and auto-sync whenever the system theme changes\n"
        "  color <color>       Set per-key color (rrggbb, '#rrggbb', or system / system-secondary)\n"
        "  effect <name|id>    Apply a built-in lighting effect (or --list to inspect effects)\n"
        "  lightbar <name|id>  Control the secondary light bar (or --list / --read)\n"
        "  off                 Turn keyboard lighting off\n"
        "  status              Show connected keyboard, battery, and detected system palette\n"
        "  help                Show this help message\n"
        "\n"
        "Common options:\n"
        "  --device <id>       Target a specific board (e.g. 05ac_024f or 05ac:024f)\n"
        "  --brightness <0-5>  Override brightness level\n"
        "  --json              Machine-readable JSON output (status, effect --list)\n"
        "\n"
        "Sync / Watch options:\n"
        "  --style <mode>      solid | two-tone | effect\n"
        "  --effect <name|id>  Effect name/ID when --style effect is used\n"
        "  --speed <1-5>       Effect speed\n"
        "\n"
        "Color options:\n"
        "  --mods <color>      Two-tone color for modifier/special keys\n"
        "  --keys <k1,k2,...>  Update only matching key labels (e.g. Esc,W,A,S,D)\n"
        "\n"
        "Effect options:\n"
        "  --color <color>     Effect color (#rrggbb or system)\n"
        "  --speed <1-5>       Effect speed (default: 3)\n"
        "  --direction <n>     Effect direction (default: 0)\n"
        "  --colorful          Enable rainbow/colorful variant\n"
        "  --list              List all effects supported by the connected board"));
}

struct ParsedArgs {
    QString command;
    QStringList positionals;
    QString deviceId;
    QString style;
    QString effectName;
    QString colorToken;
    QString modsToken;
    QString keysCsv;
    std::optional<int> brightness;
    std::optional<int> speed;
    std::optional<int> direction;
    bool colorful = false;
    bool listEffects = false;
    bool readOnly = false;
    bool json = false;
    bool help = false;
    QString error;
};

bool parseIntOption(const QString &flag, const QString &val, int minVal, int maxVal,
                    std::optional<int> &out, QString &err) {
    bool ok = false;
    const int parsed = val.toInt(&ok);
    if (!ok || parsed < minVal || parsed > maxVal) {
        err = QStringLiteral("%1 expects an integer between %2 and %3").arg(flag).arg(minVal).arg(maxVal);
        return false;
    }
    out = parsed;
    return true;
}

ParsedArgs parseArgs(const QStringList &argv) {
    ParsedArgs args;
    if (argv.size() < 2) return args;

    args.command = argv[1].trimmed().toLower();
    for (int i = 2; i < argv.size(); ++i) {
        const QString &tok = argv[i];
        auto requireValue = [&](const QString &flag) -> QString {
            if (i + 1 >= argv.size()) {
                args.error = QStringLiteral("Missing value for %1").arg(flag);
                return {};
            }
            return argv[++i];
        };

        if (tok == QLatin1String("-h") || tok == QLatin1String("--help")) {
            args.help = true;
        } else if (tok == QLatin1String("--json")) {
            args.json = true;
        } else if (tok == QLatin1String("--colorful")) {
            args.colorful = true;
        } else if (tok == QLatin1String("--list")) {
            args.listEffects = true;
        } else if (tok == QLatin1String("--read")) {
            args.readOnly = true;
        } else if (tok == QLatin1String("--device") || tok == QLatin1String("-d")) {
            args.deviceId = requireValue(tok);
        } else if (tok == QLatin1String("--style") || tok == QLatin1String("-s")) {
            args.style = requireValue(tok).trimmed().toLower();
        } else if (tok == QLatin1String("--effect")) {
            args.effectName = requireValue(tok);
        } else if (tok == QLatin1String("--color") || tok == QLatin1String("-c")) {
            args.colorToken = requireValue(tok);
        } else if (tok == QLatin1String("--mods")) {
            args.modsToken = requireValue(tok);
        } else if (tok == QLatin1String("--keys")) {
            args.keysCsv = requireValue(tok);
        } else if (tok == QLatin1String("--brightness") || tok == QLatin1String("-b")) {
            const QString val = requireValue(tok);
            if (args.error.isEmpty()) parseIntOption(tok, val, 0, 5, args.brightness, args.error);
        } else if (tok == QLatin1String("--speed")) {
            const QString val = requireValue(tok);
            if (args.error.isEmpty()) parseIntOption(tok, val, 1, 5, args.speed, args.error);
        } else if (tok == QLatin1String("--direction")) {
            const QString val = requireValue(tok);
            if (args.error.isEmpty()) parseIntOption(tok, val, 0, 10, args.direction, args.error);
        } else if (tok.startsWith(QLatin1Char('-'))) {
            args.error = QStringLiteral("Unknown option: %1").arg(tok);
        } else {
            args.positionals << tok;
        }

        if (!args.error.isEmpty()) break;
    }
    return args;
}

ThemeSyncConfig buildSyncConfig(const ParsedArgs &args) {
    ThemeSyncConfig cfg = ThemeSyncConfig::load();
    if (!args.style.isEmpty()) cfg.style = args.style;
    if (!args.effectName.isEmpty()) cfg.effectName = args.effectName;
    if (args.brightness.has_value()) cfg.brightness = *args.brightness;
    if (args.speed.has_value()) cfg.speed = *args.speed;
    return cfg;
}

bool validateSyncStyle(const QString &style, QString &err) {
    if (style == QLatin1String("solid")
        || style == QLatin1String("two-tone")
        || style == QLatin1String("effect")) {
        return true;
    }
    err = QStringLiteral("Invalid --style '%1' (expected: solid, two-tone, or effect)").arg(style);
    return false;
}

int runStatusCommand(const ParsedArgs &args) {
    const SystemPalette palette = resolveSystemPalette();
    const ThemeSyncConfig syncCfg = ThemeSyncConfig::load();
    auto backend = discoverHeadlessBackend(args.deviceId);

    QJsonObject root;
    QJsonObject palObj;
    palObj[QStringLiteral("accent")] = palette.accent.name();
    palObj[QStringLiteral("secondary")] = toHexString(deriveSecondaryColor(palette));
    palObj[QStringLiteral("window")] = palette.window.name();
    palObj[QStringLiteral("source")] = palette.source;
    palObj[QStringLiteral("isDark")] = palette.isDark;
    root[QStringLiteral("systemPalette")] = palObj;

    QJsonObject syncObj;
    syncObj[QStringLiteral("enabled")] = syncCfg.enabled;
    syncObj[QStringLiteral("style")] = syncCfg.style;
    syncObj[QStringLiteral("effectName")] = syncCfg.effectName;
    syncObj[QStringLiteral("brightness")] = syncCfg.brightness;
    syncObj[QStringLiteral("speed")] = syncCfg.speed;
    root[QStringLiteral("themeSync")] = syncObj;

    if (backend) {
        const DeviceInfo info = backend->info();
        int battery = info.battery;
        if (info.caps.hasBattery && battery < 0) {
            battery = backend->readBattery();
        }
        QJsonObject devObj;
        devObj[QStringLiteral("connected")] = true;
        devObj[QStringLiteral("id")] = QString::fromStdString(info.id);
        devObj[QStringLiteral("name")] = QString::fromStdString(info.name);
        devObj[QStringLiteral("backend")] = QString::fromStdString(info.backend);
        devObj[QStringLiteral("transport")] = QString::fromStdString(info.transport);
        devObj[QStringLiteral("battery")] = battery;
        devObj[QStringLiteral("hasPerKeyRgb")] = info.caps.hasPerKeyRgb;
        devObj[QStringLiteral("hasEffects")] = info.caps.hasEffects;
        devObj[QStringLiteral("hasLightBar")] = info.caps.hasLightBar;
        devObj[QStringLiteral("maxBrightness")] = info.caps.maxBrightness;
        root[QStringLiteral("device")] = devObj;
    } else {
        QJsonObject devObj;
        devObj[QStringLiteral("connected")] = false;
        root[QStringLiteral("device")] = devObj;
    }

    if (args.json) {
        printOut(QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)).trimmed());
        return 0;
    }

    if (backend) {
        const DeviceInfo info = backend->info();
        const int battery = root[QStringLiteral("device")].toObject()[QStringLiteral("battery")].toInt(-1);
        printOut(QStringLiteral("Device:    %1 (%2)")
                     .arg(QString::fromStdString(info.name), QString::fromStdString(info.id)));
        printOut(QStringLiteral("Transport: %1 · Backend: %2")
                     .arg(QString::fromStdString(info.transport), QString::fromStdString(info.backend)));
        if (battery >= 0) {
            printOut(QStringLiteral("Battery:   %1%").arg(battery));
        }
    } else {
        printOut(QStringLiteral("Device:    None connected"));
    }
    printOut(QStringLiteral("System:    accent %1 · secondary %2 (%3)")
                 .arg(palette.accent.name(), toHexString(deriveSecondaryColor(palette)), palette.source));
    printOut(QStringLiteral("Sync cfg:  %1 · style=%2 · brightness=%3")
                 .arg(syncCfg.enabled ? QStringLiteral("enabled") : QStringLiteral("disabled"),
                      syncCfg.style)
                 .arg(syncCfg.brightness));
    return 0;
}

int runColorCommand(const ParsedArgs &args) {
    if (args.positionals.isEmpty()) {
        printErr(QStringLiteral("Usage: linux-keyboards color <rrggbb|'#rrggbb'|system> [--mods <color>] [--keys k1,k2] [--brightness N]"));
        return 2;
    }

    const SystemPalette palette = resolveSystemPalette();
    Rgb mainColor{};
    if (!resolveColorToken(args.positionals.first(), palette, mainColor)) {
        printErr(QStringLiteral("Invalid color '%1' (expected #rrggbb or system/system-accent/system-secondary)")
                     .arg(args.positionals.first()));
        return 2;
    }

    std::optional<Rgb> modsColor;
    if (!args.modsToken.isEmpty()) {
        Rgb parsedMod{};
        if (!resolveColorToken(args.modsToken, palette, parsedMod)) {
            printErr(QStringLiteral("Invalid --mods color '%1'").arg(args.modsToken));
            return 2;
        }
        modsColor = parsedMod;
    }

    auto backend = discoverHeadlessBackend(args.deviceId);
    if (!backend) {
        printErr(QStringLiteral("No supported keyboard detected"));
        return 1;
    }

    const DeviceInfo info = backend->info();
    const ThemeSyncConfig saved = ThemeSyncConfig::load();
    const int brightness = std::clamp(args.brightness.value_or(saved.brightness),
                                      0, std::max(1, info.caps.maxBrightness));

    if (!info.caps.hasPerKeyRgb) {
        if (!info.caps.hasEffects) {
            printErr(QStringLiteral("Keyboard does not support RGB lighting"));
            return 1;
        }
        int solidId = findEffectId(backend->effects(), QStringLiteral("solid"));
        if (solidId < 0) solidId = findEffectId(backend->effects(), QStringLiteral("static"));
        if (solidId < 0) {
            for (const EffectSpec &e : backend->effects()) {
                if (!e.isOff) { solidId = e.id; break; }
            }
        }
        if (solidId < 0) {
            printErr(QStringLiteral("Keyboard does not support a solid lighting effect"));
            return 1;
        }
        AppliedLightingState st;
        st.deviceId = QString::fromStdString(info.id);
        st.mode = QStringLiteral("effects");
        st.effectId = solidId;
        st.effectColor = mainColor;
        st.brightness = brightness;
        st.speed = saved.speed;
        publishExternalLightingState(st);
        backend->applyEffect(solidId, mainColor, brightness, saved.speed, 0, false);
        printOut(QStringLiteral("Applied solid effect %1 (brightness %2)").arg(toHexString(mainColor)).arg(brightness));
        return 0;
    }

    const auto &layout = backend->layout();
    std::vector<Rgb> colors;

    if (!args.keysCsv.isEmpty()) {
        if (info.caps.hasReadBack) {
            colors = backend->readPerKey();
        }
        if (colors.size() != layout.size()) {
            colors.assign(layout.size(), Rgb{0, 0, 0});
        }
        QSet<QString> wanted;
        for (const QString &part : args.keysCsv.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            wanted.insert(part.trimmed().toLower());
        }
        int matched = 0;
        for (size_t i = 0; i < layout.size(); ++i) {
            const QString label = QString::fromStdString(layout[i].label).trimmed().toLower();
            if (wanted.contains(label)) {
                colors[i] = mainColor;
                ++matched;
            }
        }
        if (matched == 0) {
            printErr(QStringLiteral("No keys matched '%1'").arg(args.keysCsv));
            return 2;
        }
        AppliedLightingState st;
        st.deviceId = QString::fromStdString(info.id);
        st.mode = QStringLiteral("perkey");
        st.perKeyColors = colors;
        st.brightness = brightness;
        publishExternalLightingState(st);
        backend->applyPerKey(colors, brightness);
        printOut(QStringLiteral("Updated %1 key(s) to %2 (brightness %3)")
                     .arg(matched).arg(toHexString(mainColor)).arg(brightness));
        return 0;
    }

    if (modsColor.has_value()) {
        colors = buildTwoToneColors(layout, mainColor, *modsColor);
        AppliedLightingState st;
        st.deviceId = QString::fromStdString(info.id);
        st.mode = QStringLiteral("perkey");
        st.perKeyColors = colors;
        st.brightness = brightness;
        publishExternalLightingState(st);
        backend->applyPerKey(colors, brightness);
        printOut(QStringLiteral("Applied two-tone %1 / mods %2 (brightness %3)")
                     .arg(toHexString(mainColor), toHexString(*modsColor)).arg(brightness));
        return 0;
    }

    colors.assign(layout.size(), mainColor);
    AppliedLightingState st;
    st.deviceId = QString::fromStdString(info.id);
    st.mode = QStringLiteral("perkey");
    st.perKeyColors = colors;
    st.brightness = brightness;
    publishExternalLightingState(st);
    backend->applyPerKey(colors, brightness);
    printOut(QStringLiteral("Applied %1 (brightness %2)").arg(toHexString(mainColor)).arg(brightness));
    return 0;
}

int runEffectCommand(const ParsedArgs &args) {
    auto backend = discoverHeadlessBackend(args.deviceId);
    if (!backend) {
        printErr(QStringLiteral("No supported keyboard detected"));
        return 1;
    }

    const DeviceInfo info = backend->info();
    if (!info.caps.hasEffects) {
        printErr(QStringLiteral("Keyboard does not support built-in effects"));
        return 1;
    }

    if (args.listEffects) {
        if (args.json) {
            QJsonArray arr;
            for (const EffectSpec &e : backend->effects()) {
                QJsonObject obj;
                obj[QStringLiteral("id")] = e.id;
                obj[QStringLiteral("name")] = QString::fromStdString(e.name);
                obj[QStringLiteral("usesSpeed")] = e.usesSpeed;
                obj[QStringLiteral("usesDirection")] = e.usesDirection;
                arr.append(obj);
            }
            printOut(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Indented)).trimmed());
            return 0;
        }
        for (const EffectSpec &e : backend->effects()) {
            printOut(QStringLiteral("  %1\t%2").arg(e.id, 3).arg(QString::fromStdString(e.name)));
        }
        return 0;
    }

    if (args.positionals.isEmpty()) {
        printErr(QStringLiteral("Usage: linux-keyboards effect <name|id> [--color <hex|system>] [--brightness N] [--speed N]"));
        return 2;
    }

    const int effectId = findEffectId(backend->effects(), args.positionals.first());
    if (effectId < 0) {
        printErr(QStringLiteral("Unknown effect '%1'. Run 'linux-keyboards effect --list' to see available effects.")
                     .arg(args.positionals.first()));
        return 2;
    }

    const SystemPalette palette = resolveSystemPalette();
    Rgb color = toRgb(palette.accent);
    if (!args.colorToken.isEmpty() && !resolveColorToken(args.colorToken, palette, color)) {
        printErr(QStringLiteral("Invalid --color '%1'").arg(args.colorToken));
        return 2;
    }

    const ThemeSyncConfig saved = ThemeSyncConfig::load();
    const int brightness = std::clamp(args.brightness.value_or(saved.brightness),
                                      0, std::max(1, info.caps.maxBrightness));
    const int speed = std::clamp(args.speed.value_or(saved.speed),
                                 1, std::max(1, info.caps.maxSpeed));
    const int direction = args.direction.value_or(0);

    AppliedLightingState st;
    st.deviceId = QString::fromStdString(info.id);
    st.mode = QStringLiteral("effects");
    st.effectId = effectId;
    st.effectColor = color;
    st.brightness = brightness;
    st.speed = speed;
    st.direction = direction;
    st.colorful = args.colorful;
    publishExternalLightingState(st);
    backend->applyEffect(effectId, color, brightness, speed, direction, args.colorful);
    printOut(QStringLiteral("Applied effect #%1 (color %2, brightness %3, speed %4)")
                 .arg(effectId).arg(toHexString(color)).arg(brightness).arg(speed));
    return 0;
}

int runLightBarCommand(const ParsedArgs &args) {
    auto backend = discoverHeadlessBackend(args.deviceId);
    if (!backend) {
        printErr(QStringLiteral("No supported keyboard detected"));
        return 1;
    }

    const DeviceInfo info = backend->info();
    if (!info.caps.hasLightBar) {
        printErr(QStringLiteral("Keyboard does not support light bar control"));
        return 1;
    }

    if (args.listEffects) {
        if (args.json) {
            QJsonArray arr;
            for (const EffectSpec &e : backend->lightBarEffects()) {
                QJsonObject obj;
                obj[QStringLiteral("id")] = e.id;
                obj[QStringLiteral("name")] = QString::fromStdString(e.name);
                obj[QStringLiteral("usesSpeed")] = e.usesSpeed;
                arr.append(obj);
            }
            printOut(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Indented)).trimmed());
            return 0;
        }
        for (const EffectSpec &e : backend->lightBarEffects()) {
            printOut(QStringLiteral("  %1\t%2").arg(e.id, 3).arg(QString::fromStdString(e.name)));
        }
        return 0;
    }

    if (args.readOnly) {
        const LightBarState st = backend->readLightBar();
        if (args.json) {
            QJsonObject obj;
            obj[QStringLiteral("effectId")] = st.effectId;
            obj[QStringLiteral("color")] = toHexString(st.color);
            obj[QStringLiteral("brightness")] = st.brightness;
            obj[QStringLiteral("speed")] = st.speed;
            obj[QStringLiteral("colorful")] = st.colorful;
            printOut(QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Indented)).trimmed());
            return 0;
        }
        printOut(QStringLiteral("Light bar: effect #%1 · color %2 · brightness %3 · speed %4%5")
                     .arg(st.effectId)
                     .arg(toHexString(st.color))
                     .arg(st.brightness)
                     .arg(st.speed)
                     .arg(st.colorful ? QStringLiteral(" · multicolor") : QString()));
        return 0;
    }

    if (args.positionals.isEmpty()) {
        printErr(QStringLiteral("Usage: linux-keyboards lightbar <name|id|--list|--read> [--color <hex|system>] [--brightness N] [--speed N] [--colorful]"));
        return 2;
    }

    const int effectId = findEffectId(backend->lightBarEffects(), args.positionals.first());
    if (effectId < 0) {
        printErr(QStringLiteral("Unknown light bar effect '%1'. Run 'linux-keyboards lightbar --list' to see available effects.")
                     .arg(args.positionals.first()));
        return 2;
    }

    const SystemPalette palette = resolveSystemPalette();
    Rgb color = toRgb(palette.accent);
    if (!args.colorToken.isEmpty() && !resolveColorToken(args.colorToken, palette, color)) {
        printErr(QStringLiteral("Invalid --color '%1'").arg(args.colorToken));
        return 2;
    }

    const int maxBri = std::max(1, info.caps.lightBarMaxBrightness);
    const int maxSpd = std::max(1, info.caps.lightBarMaxSpeed);
    const int brightness = std::clamp(args.brightness.value_or(maxBri), 0, maxBri);
    const int speed = std::clamp(args.speed.value_or(3), 1, maxSpd);
    backend->applyLightBar(effectId, color, brightness, speed, args.colorful);
    printOut(QStringLiteral("Applied light bar effect #%1 (color %2, brightness %3, speed %4)")
                 .arg(effectId).arg(toHexString(color)).arg(brightness).arg(speed));
    return 0;
}

int runOffCommand(const ParsedArgs &args) {
    auto backend = discoverHeadlessBackend(args.deviceId);
    if (!backend) {
        printErr(QStringLiteral("No supported keyboard detected"));
        return 1;
    }

    const DeviceInfo info = backend->info();
    if (info.caps.hasEffects) {
        for (const EffectSpec &e : backend->effects()) {
            if (e.isOff) {
                AppliedLightingState st;
                st.deviceId = QString::fromStdString(info.id);
                st.mode = QStringLiteral("effects");
                st.effectId = e.id;
                st.effectColor = Rgb{0, 0, 0};
                st.brightness = 0;
                publishExternalLightingState(st);
                backend->applyEffect(e.id, Rgb{0, 0, 0}, 0, 1, 0, false);
                if (info.caps.hasLightBar) {
                    try { backend->applyLightBar(0, Rgb{0, 0, 0}, 0, 1, false); } catch (...) {}
                }
                printOut(QStringLiteral("Keyboard lighting turned off"));
                return 0;
            }
        }
    }
    if (info.caps.hasPerKeyRgb) {
        std::vector<Rgb> black(backend->layout().size(), Rgb{0, 0, 0});
        AppliedLightingState st;
        st.deviceId = QString::fromStdString(info.id);
        st.mode = QStringLiteral("perkey");
        st.perKeyColors = black;
        st.brightness = 0;
        publishExternalLightingState(st);
        backend->applyPerKey(black, 0);
        printOut(QStringLiteral("Keyboard lighting turned off"));
        return 0;
    }

    printErr(QStringLiteral("Keyboard does not support RGB control"));
    return 1;
}

int runSyncCommand(const ParsedArgs &args) {
    const ThemeSyncConfig cfg = buildSyncConfig(args);
    QString err;
    if (!validateSyncStyle(cfg.style, err)) {
        printErr(err);
        return 2;
    }

    auto backend = discoverHeadlessBackend(args.deviceId);
    if (!backend) {
        printErr(QStringLiteral("No supported keyboard detected"));
        return 1;
    }

    const SystemPalette palette = resolveSystemPalette();
    AppliedLightingState applied;
    const QString summary = applyThemeSyncToBackend(*backend, cfg, palette, nullptr, &applied, true);
    printOut(summary);
    return 0;
}

// Re-register watched files and their parent directories so atomic saves
// (temp file + rename, as used by Matugen / KConfig) always trigger updates.
void refreshWatchedPaths(QFileSystemWatcher &watcher, const SystemPalette &palette) {
    const QStringList existingFiles = watcher.files();
    if (!existingFiles.isEmpty()) watcher.removePaths(existingFiles);
    const QStringList existingDirs = watcher.directories();
    if (!existingDirs.isEmpty()) watcher.removePaths(existingDirs);

    QSet<QString> dirs;
    for (const QString &filePath : palette.watchedFiles) {
        const QFileInfo fi(filePath);
        if (fi.exists()) watcher.addPath(filePath);
        const QString parentDir = fi.absolutePath();
        if (QFileInfo::exists(parentDir)) dirs.insert(parentDir);
    }
    for (const QString &dir : dirs) {
        watcher.addPath(dir);
    }
}

int runWatchCommand(const ParsedArgs &args, QCoreApplication &app) {
    const ThemeSyncConfig baseCfg = buildSyncConfig(args);
    QString err;
    if (!validateSyncStyle(baseCfg.style, err)) {
        printErr(err);
        return 2;
    }

    std::unique_ptr<KeyboardBackend> backend;
    QString lastSignature;
    QString lastGoodSource;
    QFileSystemWatcher watcher;

    auto syncNow = [&](bool force) {
        const SystemPalette palette = resolveSystemPalette();
        refreshWatchedPaths(watcher, palette);

        // If a real theme file was previously loaded and momentarily reads as "default"
        // (e.g. truncated mid-write during an atomic theme update), wait for the next event.
        if (!force && !lastGoodSource.isEmpty() && palette.source == QLatin1String("default")) {
            return;
        }
        if (palette.source != QLatin1String("default")) {
            lastGoodSource = palette.source;
        }

        // Reload saved settings on each tick so changes made in the GUI take effect live,
        // while still honoring explicit CLI overrides.
        ThemeSyncConfig cfg = buildSyncConfig(args);
        if (!validateSyncStyle(cfg.style, err)) cfg.style = baseCfg.style;

        if (!backend || !isHidDevicePlugged(backend->info().id)) {
            backend = discoverHeadlessBackend(args.deviceId);
            if (!backend) {
                if (!lastSignature.isEmpty()) {
                    printOut(QStringLiteral("Keyboard disconnected — waiting for reconnect…"));
                    lastSignature.clear();
                }
                return;
            }
            force = true;  // Always re-apply after a fresh connection or reconnect
        }

        const QString devId = QString::fromStdString(backend->info().id);
        const QString signature = QStringLiteral("%1|%2|%3|%4|%5|%6")
                                      .arg(devId,
                                           palette.accent.name(),
                                           toHexString(deriveSecondaryColor(palette)),
                                           cfg.style,
                                           cfg.effectName)
                                      .arg(cfg.brightness);
        if (!force && signature == lastSignature) return;

        try {
            AppliedLightingState applied;
            const QString summary = applyThemeSyncToBackend(*backend, cfg, palette, nullptr, &applied, true);
            lastSignature = signature;
            printOut(summary);
        } catch (const std::exception &ex) {
            printErr(QStringLiteral("Sync failed: %1").arg(QString::fromUtf8(ex.what())));
            backend.reset();
            lastSignature.clear();
        }
    };

    QTimer debounceTimer;
    debounceTimer.setSingleShot(true);
    debounceTimer.setInterval(kWatchDebounceMs);
    QObject::connect(&debounceTimer, &QTimer::timeout, &app, [&]() { syncNow(false); });

    QObject::connect(&watcher, &QFileSystemWatcher::fileChanged, &app, [&]() { debounceTimer.start(); });
    QObject::connect(&watcher, &QFileSystemWatcher::directoryChanged, &app, [&]() { debounceTimer.start(); });

    QTimer reconnectTimer;
    reconnectTimer.setInterval(kReconnectPollMs);
    QObject::connect(&reconnectTimer, &QTimer::timeout, &app, [&]() {
        if (!backend) {
            syncNow(true);
        } else if (!isHidDevicePlugged(backend->info().id)) {
            backend.reset();
            lastSignature.clear();
            printOut(QStringLiteral("Keyboard disconnected — waiting for reconnect…"));
        }
    });
    reconnectTimer.start();

    // Clean shutdown on SIGINT / SIGTERM (or Ctrl+C on Windows)
#ifdef _WIN32
    gWatchApp = &app;
    ::SetConsoleCtrlHandler(handleWindowsCtrl, TRUE);
#else
    std::unique_ptr<QSocketNotifier> sigNotifier;
    if (::pipe(gSignalPipe) == 0) {
        std::signal(SIGINT, handleTerminationSignal);
        std::signal(SIGTERM, handleTerminationSignal);
        sigNotifier = std::make_unique<QSocketNotifier>(gSignalPipe[0], QSocketNotifier::Read);
        QObject::connect(sigNotifier.get(), &QSocketNotifier::activated, &app, [&]() {
            char buf[16];
            const ssize_t n = ::read(gSignalPipe[0], buf, sizeof(buf));
            (void)n;
            app.quit();
        });
    }
#endif

    printOut(QStringLiteral("Watching system theme for changes (Ctrl+C to stop)…"));
    syncNow(true);
    const int rc = app.exec();

#ifdef _WIN32
    ::SetConsoleCtrlHandler(handleWindowsCtrl, FALSE);
    gWatchApp = nullptr;
#else
    if (gSignalPipe[0] >= 0) {
        ::close(gSignalPipe[0]);
        ::close(gSignalPipe[1]);
        gSignalPipe[0] = gSignalPipe[1] = -1;
    }
#endif
    return rc;
}

}  // namespace

bool isCliInvocation(int argc, char **argv) {
    if (argc <= 1) return false;
    const QString first = QString::fromLocal8Bit(argv[1]).trimmed().toLower();
    static const QSet<QString> kCliCommands = {
        QStringLiteral("sync"),      QStringLiteral("watch"),
        QStringLiteral("color"),     QStringLiteral("effect"),
        QStringLiteral("lightbar"),  QStringLiteral("off"),
        QStringLiteral("status"),    QStringLiteral("help"),
        QStringLiteral("-h"),        QStringLiteral("--help"),
        QStringLiteral("-v"),        QStringLiteral("--version"),
    };
    return kCliCommands.contains(first);
}

int runCli(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Linux Keyboards"));
    app.setOrganizationName(QStringLiteral("linux-keyboards"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));

    const ParsedArgs args = parseArgs(app.arguments());
    if (!args.error.isEmpty()) {
        printErr(args.error);
        return 2;
    }
    if (args.help || args.command == QLatin1String("help")
        || args.command == QLatin1String("-h") || args.command == QLatin1String("--help")) {
        printUsage();
        return 0;
    }
    if (args.command == QLatin1String("-v") || args.command == QLatin1String("--version")) {
        printOut(QStringLiteral("linux-keyboards %1").arg(app.applicationVersion()));
        return 0;
    }

    try {
        if (args.command == QLatin1String("status")) return runStatusCommand(args);
        if (args.command == QLatin1String("color")) return runColorCommand(args);
        if (args.command == QLatin1String("effect")) return runEffectCommand(args);
        if (args.command == QLatin1String("lightbar")) return runLightBarCommand(args);
        if (args.command == QLatin1String("off")) return runOffCommand(args);
        if (args.command == QLatin1String("sync")) return runSyncCommand(args);
        if (args.command == QLatin1String("watch")) return runWatchCommand(args, app);
    } catch (const std::exception &ex) {
        printErr(QStringLiteral("Error: %1").arg(QString::fromUtf8(ex.what())));
        return 1;
    }

    printErr(QStringLiteral("Unknown command: %1").arg(args.command));
    printUsage();
    return 2;
}

}  // namespace g70
