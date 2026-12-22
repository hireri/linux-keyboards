#include "system_palette.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace g70 {

namespace {

constexpr double kDarkLuminanceThreshold = 0.45;
constexpr double kLightTextLuminanceThreshold = 0.55;
constexpr int kMinDistinctColorDelta = 28;
constexpr int kDefaultBrightness = 4;
constexpr int kDefaultSpeed = 3;

double luminance(const QColor &c) {
    return 0.2126 * c.redF() + 0.7152 * c.greenF() + 0.0722 * c.blueF();
}

QColor withAlpha(const QColor &c, double a) {
    QColor out = c;
    out.setAlphaF(float(std::clamp(a, 0.0, 1.0)));
    return out;
}

QColor mixColors(const QColor &a, const QColor &b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(
        float(a.redF() + (b.redF() - a.redF()) * t),
        float(a.greenF() + (b.greenF() - a.greenF()) * t),
        float(a.blueF() + (b.blueF() - a.blueF()) * t),
        1.0f);
}

void appendUniquePath(QStringList &paths, const QString &path) {
    if (!path.isEmpty() && !paths.contains(path)) {
        paths.append(path);
    }
}

void populateFromPalette(SystemPalette &out, const QPalette &pal, const QString &source) {
    out.qtPalette = pal;
    out.hasQtPalette = true;
    out.accent = pal.color(QPalette::Highlight);
    out.secondary = pal.color(QPalette::Link);
    if (!out.secondary.isValid()) out.secondary = out.accent;
    out.window = pal.color(QPalette::Window);
    out.surface = pal.color(QPalette::Base);
    out.text = pal.color(QPalette::WindowText);
    out.isDark = luminance(out.window) < kDarkLuminanceThreshold;
    out.source = source;
}

// Parse GTK3/GTK4 CSS files (used by GNOME, Matugen GTK templates, and wallust)
// for @define-color accent_bg_color / theme_selected_bg_color.
bool loadGtkCssColors(const QString &path, SystemPalette &out) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return false;

    const QString css = QString::fromUtf8(file.readAll());
    auto findDefineColor = [&](const QStringList &names) -> QColor {
        for (const QString &name : names) {
            const QRegularExpression re(
                QStringLiteral("@define-color\\s+%1\\s+(#[0-9a-fA-F]{6})\\b").arg(name));
            const QRegularExpressionMatch m = re.match(css);
            if (m.hasMatch()) {
                QColor c(m.captured(1));
                if (c.isValid()) return c;
            }
        }
        return {};
    };

    const QColor accent = findDefineColor({
        QStringLiteral("accent_bg_color"),
        QStringLiteral("accent_color"),
        QStringLiteral("theme_selected_bg_color"),
    });
    if (!accent.isValid()) return false;

    const QColor winBg = findDefineColor({
        QStringLiteral("window_bg_color"),
        QStringLiteral("theme_bg_color"),
    });
    const QColor viewBg = findDefineColor({
        QStringLiteral("view_bg_color"),
        QStringLiteral("theme_base_color"),
    });
    const QColor winFg = findDefineColor({
        QStringLiteral("window_fg_color"),
        QStringLiteral("theme_fg_color"),
    });

    out.accent = accent;
    out.secondary = accent;
    if (winBg.isValid()) {
        out.window = winBg;
        out.isDark = luminance(winBg) < kDarkLuminanceThreshold;
    }
    if (viewBg.isValid()) out.surface = viewBg;
    if (winFg.isValid()) out.text = winFg;
    out.source = QStringLiteral("gtk (%1)").arg(QFileInfo(path).dir().dirName());
    return true;
}

bool isModifierOrSpecialKey(const KeySpec &key) {
    if (key.w >= 1.25 || key.y <= 0.1) return true;
    const QString label = QString::fromStdString(key.label).trimmed().toLower();
    if (label.isEmpty()) return true;
    if (label.size() == 1) {
        const QChar ch = label.at(0);
        return !(ch.isLetterOrNumber());
    }
    static const QStringList kSpecialPrefixes = {
        QStringLiteral("esc"),   QStringLiteral("tab"),  QStringLiteral("caps"),
        QStringLiteral("shift"), QStringLiteral("ctrl"), QStringLiteral("alt"),
        QStringLiteral("win"),   QStringLiteral("meta"), QStringLiteral("super"),
        QStringLiteral("cmd"),   QStringLiteral("fn"),   QStringLiteral("enter"),
        QStringLiteral("ret"),   QStringLiteral("back"), QStringLiteral("space"),
        QStringLiteral("del"),   QStringLiteral("ins"),  QStringLiteral("home"),
        QStringLiteral("end"),   QStringLiteral("pg"),   QStringLiteral("prt"),
        QStringLiteral("up"),    QStringLiteral("down"), QStringLiteral("left"),
        QStringLiteral("right"), QStringLiteral("menu"), QStringLiteral("f1"),
        QStringLiteral("f2"),    QStringLiteral("f3"),   QStringLiteral("f4"),
        QStringLiteral("f5"),    QStringLiteral("f6"),   QStringLiteral("f7"),
        QStringLiteral("f8"),    QStringLiteral("f9"),
    };
    for (const QString &prefix : kSpecialPrefixes) {
        if (label.startsWith(prefix)) return true;
    }
    return false;
}

int colorDistance(const QColor &a, const QColor &b) {
    return std::abs(a.red() - b.red())
         + std::abs(a.green() - b.green())
         + std::abs(a.blue() - b.blue());
}

}  // namespace

QColor parseIniColor(const QVariant &val, const QColor &fallback) {
    if (!val.isValid()) return fallback;
    if (val.metaType().id() == QMetaType::QStringList) {
        const QStringList parts = val.toStringList();
        if (parts.size() < 3) return fallback;
        bool ok0 = false, ok1 = false, ok2 = false;
        const int r = parts[0].trimmed().toInt(&ok0);
        const int g = parts[1].trimmed().toInt(&ok1);
        const int b = parts[2].trimmed().toInt(&ok2);
        if (!ok0 || !ok1 || !ok2) return fallback;

        int a = 255;
        if (parts.size() >= 4) {
            bool ok3 = false;
            const int parsedA = parts[3].trimmed().toInt(&ok3);
            if (ok3) a = parsedA;
        }
        return QColor(std::clamp(r, 0, 255), std::clamp(g, 0, 255),
                      std::clamp(b, 0, 255), std::clamp(a, 0, 255));
    }

    const QString s = val.toString().trimmed();
    if (s.isEmpty()) return fallback;
    if (s.contains(QLatin1Char(','))) {
        return parseIniColor(QVariant(s.split(QLatin1Char(','))), fallback);
    }
    QColor c(s);
    return c.isValid() ? c : fallback;
}

bool loadQt6ctConfPalette(const QString &path, QPalette &out) {
    QSettings s(path, QSettings::IniFormat);
    s.beginGroup(QStringLiteral("ColorScheme"));
    const QStringList active = s.value(QStringLiteral("active_colors")).toStringList();
    if (active.size() < 16) return false;
    const QStringList disabled = s.value(QStringLiteral("disabled_colors")).toStringList();
    const QStringList inactive = s.value(QStringLiteral("inactive_colors")).toStringList();

    static constexpr QPalette::ColorRole kRoles[] = {
        QPalette::WindowText, QPalette::Button, QPalette::Light, QPalette::Midlight,
        QPalette::Dark, QPalette::Mid, QPalette::Text, QPalette::BrightText,
        QPalette::ButtonText, QPalette::Base, QPalette::Window, QPalette::Shadow,
        QPalette::Highlight, QPalette::HighlightedText, QPalette::Link, QPalette::LinkVisited,
        QPalette::AlternateBase, QPalette::NoRole, QPalette::ToolTipBase, QPalette::ToolTipText,
        QPalette::PlaceholderText,
    };

    QPalette pal;
    auto applyGroup = [&](QPalette::ColorGroup grp, const QStringList &list) {
        const int count = std::min(int(list.size()), int(std::size(kRoles)));
        for (int i = 0; i < count; ++i) {
            if (kRoles[i] == QPalette::NoRole) continue;
            QColor c(list[i].trimmed());
            if (c.isValid()) pal.setColor(grp, kRoles[i], c);
        }
    };
    applyGroup(QPalette::Active, active);
    applyGroup(QPalette::Inactive, inactive.size() >= 16 ? inactive : active);
    applyGroup(QPalette::Disabled, disabled.size() >= 16 ? disabled : active);
    out = pal;
    return true;
}

bool loadKdeColorsPalette(const QString &path, QPalette &out) {
    if (!QFileInfo::exists(path)) return false;
    QSettings s(path, QSettings::IniFormat);

    const QColor winBg = parseIniColor(s.value(QStringLiteral("Colors:Window/BackgroundNormal")));
    const QColor winFg = parseIniColor(s.value(QStringLiteral("Colors:Window/ForegroundNormal")));
    if (!winBg.isValid() || !winFg.isValid()) return false;

    const bool dark = luminance(winBg) < kDarkLuminanceThreshold;
    const QColor viewBg = parseIniColor(s.value(QStringLiteral("Colors:View/BackgroundNormal")),
                                        dark ? winBg.darker(115) : QColor(Qt::white));
    const QColor viewAlt = parseIniColor(s.value(QStringLiteral("Colors:View/BackgroundAlternate")),
                                         mixColors(viewBg, winBg, 0.5));
    const QColor viewFg = parseIniColor(s.value(QStringLiteral("Colors:View/ForegroundNormal")), winFg);
    const QColor btnBg = parseIniColor(s.value(QStringLiteral("Colors:Button/BackgroundNormal")),
                                       mixColors(winBg, viewBg, 0.35));
    const QColor btnFg = parseIniColor(s.value(QStringLiteral("Colors:Button/ForegroundNormal")), winFg);
    const QColor selBg = parseIniColor(s.value(QStringLiteral("Colors:Selection/BackgroundNormal")),
                                       QColor(QStringLiteral("#3daee9")));
    const QColor selFg = parseIniColor(
        s.value(QStringLiteral("Colors:Selection/ForegroundNormal")),
        luminance(selBg) > kLightTextLuminanceThreshold ? QColor(QStringLiteral("#111114")) : QColor(Qt::white));
    const QColor tipBg = parseIniColor(s.value(QStringLiteral("Colors:Tooltip/BackgroundNormal")), winBg);
    const QColor tipFg = parseIniColor(s.value(QStringLiteral("Colors:Tooltip/ForegroundNormal")), winFg);
    const QColor link = parseIniColor(s.value(QStringLiteral("Colors:Window/ForegroundLink")),
                                      parseIniColor(s.value(QStringLiteral("Colors:View/ForegroundLink")), selBg));
    const QColor linkVisited = parseIniColor(s.value(QStringLiteral("Colors:Window/ForegroundVisited")),
                                             link.darker(115));
    const QColor inactiveFg = parseIniColor(s.value(QStringLiteral("Colors:Window/ForegroundInactive")),
                                            withAlpha(winFg, 0.55));
    const QColor disabledFg = withAlpha(inactiveFg, 0.55);

    QPalette pal;
    pal.setColor(QPalette::Window, winBg);
    pal.setColor(QPalette::WindowText, winFg);
    pal.setColor(QPalette::Base, viewBg);
    pal.setColor(QPalette::AlternateBase, viewAlt);
    pal.setColor(QPalette::Button, btnBg);
    pal.setColor(QPalette::ButtonText, btnFg);
    pal.setColor(QPalette::Text, viewFg);
    pal.setColor(QPalette::BrightText, dark ? QColor(Qt::white) : QColor(Qt::black));
    pal.setColor(QPalette::Highlight, selBg);
    pal.setColor(QPalette::HighlightedText, selFg);
    pal.setColor(QPalette::ToolTipBase, tipBg);
    pal.setColor(QPalette::ToolTipText, tipFg);
    pal.setColor(QPalette::Link, link);
    pal.setColor(QPalette::LinkVisited, linkVisited);
    pal.setColor(QPalette::Dark, winBg.darker(150));
    pal.setColor(QPalette::Mid, winBg.darker(120));
    pal.setColor(QPalette::Midlight, mixColors(btnBg, winBg.lighter(130), 0.5));
    pal.setColor(QPalette::Light, winBg.lighter(135));
    pal.setColor(QPalette::Shadow, winBg.darker(180));
    pal.setColor(QPalette::PlaceholderText, withAlpha(viewFg, 0.45));

    pal.setColor(QPalette::Disabled, QPalette::WindowText, disabledFg);
    pal.setColor(QPalette::Disabled, QPalette::Text, disabledFg);
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, disabledFg);
    pal.setColor(QPalette::Disabled, QPalette::Highlight, winBg.darker(120));
    pal.setColor(QPalette::Disabled, QPalette::HighlightedText, disabledFg);

    out = pal;
    return true;
}

SystemPalette resolveSystemPalette() {
    SystemPalette result;
    const QString home = QDir::homePath();
    const QString qt6ctConf = home + QStringLiteral("/.config/qt6ct/qt6ct.conf");
    const QString kdeGlobals = home + QStringLiteral("/.config/kdeglobals");
    const QString gtk4Css = home + QStringLiteral("/.config/gtk-4.0/gtk.css");
    const QString gtk3Css = home + QStringLiteral("/.config/gtk-3.0/gtk.css");

    appendUniquePath(result.watchedFiles, qt6ctConf);

    if (QFileInfo::exists(qt6ctConf)) {
        QSettings s(qt6ctConf, QSettings::IniFormat);
        const bool customPal = s.value(QStringLiteral("Appearance/custom_palette"), false).toBool();
        const QString schemePath = s.value(QStringLiteral("Appearance/color_scheme_path")).toString().trimmed();
        if (!schemePath.isEmpty()) appendUniquePath(result.watchedFiles, schemePath);

        if (customPal && !schemePath.isEmpty() && QFileInfo::exists(schemePath)) {
            QPalette pal;
            if (loadKdeColorsPalette(schemePath, pal) || loadQt6ctConfPalette(schemePath, pal)) {
                populateFromPalette(result, pal,
                                    QStringLiteral("qt6ct (%1)").arg(QFileInfo(schemePath).fileName()));
                return result;
            }
        }
    }

    appendUniquePath(result.watchedFiles, kdeGlobals);
    if (QFileInfo::exists(kdeGlobals)) {
        QPalette pal;
        if (loadKdeColorsPalette(kdeGlobals, pal)) {
            populateFromPalette(result, pal, QStringLiteral("kdeglobals"));
            return result;
        }
    }

    appendUniquePath(result.watchedFiles, gtk4Css);
    appendUniquePath(result.watchedFiles, gtk3Css);
    if (loadGtkCssColors(gtk4Css, result) || loadGtkCssColors(gtk3Css, result)) {
        return result;
    }

    result.source = QStringLiteral("default");
    return result;
}

bool resolveColorToken(const QString &token, const SystemPalette &palette, Rgb &out) {
    const QString cleaned = token.trimmed().toLower();
    if (cleaned.isEmpty()) return false;

    if (cleaned == QLatin1String("system") || cleaned == QLatin1String("system-accent")
        || cleaned == QLatin1String("accent")) {
        out = toRgb(palette.accent);
        return true;
    }
    if (cleaned == QLatin1String("system-secondary") || cleaned == QLatin1String("system-link")
        || cleaned == QLatin1String("secondary")) {
        out = deriveSecondaryColor(palette);
        return true;
    }
    if (cleaned == QLatin1String("system-bg") || cleaned == QLatin1String("system-window")) {
        out = toRgb(palette.window);
        return true;
    }
    if (cleaned == QLatin1String("system-surface")) {
        out = toRgb(palette.surface);
        return true;
    }
    if (cleaned == QLatin1String("system-text")) {
        out = toRgb(palette.text);
        return true;
    }

    QString hex = cleaned;
    if (!hex.startsWith(QLatin1Char('#')) && hex.size() == 6) {
        hex.prepend(QLatin1Char('#'));
    }
    const QColor parsed(hex);
    if (!parsed.isValid()) return false;
    out = toRgb(parsed);
    return true;
}

Rgb deriveSecondaryColor(const SystemPalette &palette) {
    if (palette.secondary.isValid()
        && colorDistance(palette.accent, palette.secondary) >= kMinDistinctColorDelta) {
        return toRgb(palette.secondary);
    }

    // Shift hue slightly and soften saturation so two-tone stays visibly distinct on LEDs.
    float h = 0.0f, s = 0.0f, v = 0.0f;
    palette.accent.getHsvF(&h, &s, &v);
    if (h < 0.0f) {
        return toRgb(palette.text);
    }
    const float shiftedHue = std::fmod(h + 0.08f, 1.0f);
    const float adjustedSat = std::clamp(s * 0.72f, 0.15f, 1.0f);
    const float adjustedVal = std::clamp(v * 0.90f, 0.35f, 1.0f);
    return toRgb(QColor::fromHsvF(shiftedHue, adjustedSat, adjustedVal));
}

std::vector<Rgb> buildTwoToneColors(const std::vector<KeySpec> &layout,
                                    Rgb alphaColor, Rgb modColor) {
    std::vector<Rgb> colors;
    colors.reserve(layout.size());
    for (const KeySpec &key : layout) {
        colors.push_back(isModifierOrSpecialKey(key) ? modColor : alphaColor);
    }
    return colors;
}

int findEffectId(const std::vector<EffectSpec> &effects, const QString &nameOrId) {
    const QString query = nameOrId.trimmed();
    if (query.isEmpty()) return -1;

    bool isNumber = false;
    const int numericId = query.toInt(&isNumber);
    if (isNumber) {
        for (const EffectSpec &e : effects) {
            if (e.id == numericId) return e.id;
        }
        return -1;
    }

    const QString lower = query.toLower();
    // Exact case-insensitive match first, then prefix/substring match.
    for (const EffectSpec &e : effects) {
        if (QString::fromStdString(e.name).toLower() == lower) return e.id;
    }
    for (const EffectSpec &e : effects) {
        if (QString::fromStdString(e.name).toLower().contains(lower)) return e.id;
    }
    for (const EffectSpec &e : effects) {
        const QString name = QString::fromStdString(e.name).toLower();
        if (name.size() >= 4 && lower.contains(name)) return e.id;
    }
    return -1;
}

ThemeSyncConfig ThemeSyncConfig::load() {
    QSettings s(QStringLiteral("linux-keyboards"), QStringLiteral("Linux Keyboards"));
    ThemeSyncConfig cfg;
    cfg.enabled = s.value(QStringLiteral("themeSync/enabled"), false).toBool();
    cfg.style = s.value(QStringLiteral("themeSync/style"), QStringLiteral("solid")).toString().trimmed().toLower();
    if (cfg.style != QLatin1String("solid")
        && cfg.style != QLatin1String("two-tone")
        && cfg.style != QLatin1String("effect")) {
        cfg.style = QStringLiteral("solid");
    }
    cfg.effectName = s.value(QStringLiteral("themeSync/effectName"), QStringLiteral("Breathing")).toString().trimmed();
    if (cfg.effectName.isEmpty()) cfg.effectName = QStringLiteral("Breathing");
    cfg.brightness = std::clamp(s.value(QStringLiteral("themeSync/brightness"), kDefaultBrightness).toInt(), 0, 5);
    cfg.speed = std::clamp(s.value(QStringLiteral("themeSync/speed"), kDefaultSpeed).toInt(), 1, 5);
    return cfg;
}

void ThemeSyncConfig::save() const {
    QSettings s(QStringLiteral("linux-keyboards"), QStringLiteral("Linux Keyboards"));
    s.setValue(QStringLiteral("themeSync/enabled"), enabled);
    s.setValue(QStringLiteral("themeSync/style"), style);
    s.setValue(QStringLiteral("themeSync/effectName"), effectName);
    s.setValue(QStringLiteral("themeSync/brightness"), brightness);
    s.setValue(QStringLiteral("themeSync/speed"), speed);
}

QString externalLightingStatePath() {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty()) {
        dir = QDir::tempPath();
    } else {
        QDir().mkpath(dir);
    }
#ifdef _WIN32
    return dir + QStringLiteral("/linux-keyboards-lighting-state.json");
#else
    return dir + QStringLiteral("/linux-keyboards-%1-lighting-state.json").arg(::getuid());
#endif
}

void publishExternalLightingState(const AppliedLightingState &state) {
    if (state.deviceId.isEmpty() || state.mode.isEmpty()) return;

    QJsonObject obj;
    obj[QStringLiteral("timestamp")] = QDateTime::currentMSecsSinceEpoch();
    obj[QStringLiteral("deviceId")] = state.deviceId;
    obj[QStringLiteral("mode")] = state.mode;
    obj[QStringLiteral("brightness")] = state.brightness;

    if (state.mode == QLatin1String("perkey")) {
        QJsonArray arr;
        for (const Rgb &c : state.perKeyColors) {
            arr.append(toHexString(c));
        }
        obj[QStringLiteral("colors")] = arr;
    } else if (state.mode == QLatin1String("effects")) {
        obj[QStringLiteral("effectId")] = state.effectId;
        obj[QStringLiteral("effectColor")] = toHexString(state.effectColor);
        obj[QStringLiteral("speed")] = state.speed;
        obj[QStringLiteral("direction")] = state.direction;
        obj[QStringLiteral("colorful")] = state.colorful;
    }

    QSaveFile file(externalLightingStatePath());
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        file.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        file.commit();
    }
}

QString applyThemeSyncToBackend(KeyboardBackend &backend,
                                const ThemeSyncConfig &config,
                                const SystemPalette &palette,
                                std::vector<Rgb> *outPerKeyColors,
                                AppliedLightingState *outState,
                                bool publishExternal) {
    auto firstNonOffEffectId = [](const std::vector<EffectSpec> &effects) -> int {
        for (const EffectSpec &e : effects) {
            if (!e.isOff) return e.id;
        }
        return -1;
    };

    const DeviceInfo info = backend.info();
    const int brightness = std::clamp(config.brightness, 0, std::max(1, info.caps.maxBrightness));
    const int speed = std::clamp(config.speed, 1, std::max(1, info.caps.maxSpeed));
    const Rgb accent = toRgb(palette.accent);

    if (config.style == QLatin1String("effect") && info.caps.hasEffects) {
        int effectId = findEffectId(backend.effects(), config.effectName);
        if (effectId < 0) {
            effectId = firstNonOffEffectId(backend.effects());
        }
        if (effectId >= 0) {
            if (outState) {
                outState->deviceId = QString::fromStdString(info.id);
                outState->mode = QStringLiteral("effects");
                outState->effectId = effectId;
                outState->effectColor = accent;
                outState->brightness = brightness;
                outState->speed = speed;
                outState->direction = 0;
                outState->colorful = false;
                if (publishExternal) publishExternalLightingState(*outState);
            }
            backend.applyEffect(effectId, accent, brightness, speed, 0, false);
            return QStringLiteral("Synced effect (%1) to %2 (%3)")
                .arg(config.effectName, toHexString(accent), palette.source);
        }
    }

    if (info.caps.hasPerKeyRgb) {
        std::vector<Rgb> colors;
        if (config.style == QLatin1String("two-tone")) {
            const Rgb secondary = deriveSecondaryColor(palette);
            colors = buildTwoToneColors(backend.layout(), secondary, accent);
            if (outPerKeyColors) *outPerKeyColors = colors;
            if (outState) {
                outState->deviceId = QString::fromStdString(info.id);
                outState->mode = QStringLiteral("perkey");
                outState->perKeyColors = colors;
                outState->brightness = brightness;
                if (publishExternal) publishExternalLightingState(*outState);
            }
            backend.applyPerKey(colors, brightness);
            return QStringLiteral("Synced two-tone (%1 / %2) from %3")
                .arg(toHexString(accent), toHexString(secondary), palette.source);
        }

        colors.assign(backend.layout().size(), accent);
        if (outPerKeyColors) *outPerKeyColors = colors;
        if (outState) {
            outState->deviceId = QString::fromStdString(info.id);
            outState->mode = QStringLiteral("perkey");
            outState->perKeyColors = colors;
            outState->brightness = brightness;
            publishExternalLightingState(*outState);
        }
        backend.applyPerKey(colors, brightness);
        return QStringLiteral("Synced solid %1 from %2")
            .arg(toHexString(accent), palette.source);
    }

    // Fallback for effect-only boards (e.g. VIA RGB without per-key support)
    if (info.caps.hasEffects) {
        int effectId = findEffectId(backend.effects(), QStringLiteral("solid"));
        if (effectId < 0) effectId = findEffectId(backend.effects(), QStringLiteral("static"));
        if (effectId < 0) effectId = firstNonOffEffectId(backend.effects());
        if (effectId >= 0) {
            if (outState) {
                outState->deviceId = QString::fromStdString(info.id);
                outState->mode = QStringLiteral("effects");
                outState->effectId = effectId;
                outState->effectColor = accent;
                outState->brightness = brightness;
                outState->speed = speed;
                outState->direction = 0;
                outState->colorful = false;
                if (publishExternal) publishExternalLightingState(*outState);
            }
            backend.applyEffect(effectId, accent, brightness, speed, 0, false);
            return QStringLiteral("Synced solid effect %1 from %2")
                .arg(toHexString(accent), palette.source);
        }
    }

    throw DeviceError("Connected keyboard does not support RGB lighting");
}

}  // namespace g70
