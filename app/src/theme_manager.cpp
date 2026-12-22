#include "theme_manager.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibraryInfo>
#include <QProcess>
#include <QQuickStyle>
#include <QSettings>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <QUrl>

#include <algorithm>

namespace {

inline double luminance(const QColor &c) {
    return 0.2126 * c.redF() + 0.7152 * c.greenF() + 0.0722 * c.blueF();
}

inline QColor withAlpha(const QColor &c, double a) {
    QColor out = c;
    out.setAlphaF(float(std::clamp(a, 0.0, 1.0)));
    return out;
}

inline QColor mixColors(const QColor &a, const QColor &b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(
        float(a.redF() + (b.redF() - a.redF()) * t),
        float(a.greenF() + (b.greenF() - a.greenF()) * t),
        float(a.blueF() + (b.blueF() - a.blueF()) * t),
        1.0f);
}

QColor jsonColor(const QJsonObject &obj, const QString &key, const QColor &fallback = QColor()) {
    const QString s = obj.value(key).toString().trimmed();
    if (s.isEmpty()) return fallback;
    QColor c(s);
    return c.isValid() ? c : fallback;
}

QString rgbCsv(const QColor &c) {
    return QStringLiteral("%1,%2,%3").arg(c.red()).arg(c.green()).arg(c.blue());
}

// Writes a KDE KColorScheme (.colors) file so org.kde.desktop / Kirigami.Theme
// picks up our custom palette live when KDE_COLOR_SCHEME_PATH is set on qApp.
QString writeKdeColorScheme(const QString &id, const QString &name, const QPalette &pal) {
    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                           + QStringLiteral("/themes");
    QDir().mkpath(cacheDir);
    const QString path = cacheDir + QStringLiteral("/") + id + QStringLiteral(".colors");

    const QColor winBg = pal.color(QPalette::Window);
    const QColor winAlt = pal.color(QPalette::AlternateBase);
    const QColor winFg = pal.color(QPalette::WindowText);
    const QColor viewBg = pal.color(QPalette::Base);
    const QColor viewFg = pal.color(QPalette::Text);
    const QColor btnBg = pal.color(QPalette::Button);
    const QColor btnFg = pal.color(QPalette::ButtonText);
    const QColor selBg = pal.color(QPalette::Highlight);
    const QColor selFg = pal.color(QPalette::HighlightedText);
    const QColor tipBg = pal.color(QPalette::ToolTipBase);
    const QColor tipFg = pal.color(QPalette::ToolTipText);
    const QColor link = pal.color(QPalette::Link);
    const QColor inactive = pal.color(QPalette::Disabled, QPalette::Text);
    const QColor hover = mixColors(selBg, winFg, 0.15);

    QString ini;
    ini += QStringLiteral("[General]\nName=%1\n\n").arg(name);

    auto addSection = [&](const QString &sec, const QColor &bg, const QColor &bgAlt, const QColor &fg) {
        ini += QStringLiteral("[%1]\n").arg(sec);
        ini += QStringLiteral("BackgroundNormal=%1\n").arg(rgbCsv(bg));
        ini += QStringLiteral("BackgroundAlternate=%1\n").arg(rgbCsv(bgAlt));
        ini += QStringLiteral("ForegroundNormal=%1\n").arg(rgbCsv(fg));
        ini += QStringLiteral("ForegroundInactive=%1\n").arg(rgbCsv(inactive));
        ini += QStringLiteral("ForegroundActive=%1\n").arg(rgbCsv(selBg));
        ini += QStringLiteral("ForegroundLink=%1\n").arg(rgbCsv(link));
        ini += QStringLiteral("ForegroundVisited=%1\n").arg(rgbCsv(link.darker(115)));
        ini += QStringLiteral("ForegroundNegative=255,69,58\n");
        ini += QStringLiteral("ForegroundNeutral=255,159,10\n");
        ini += QStringLiteral("ForegroundPositive=52,199,89\n");
        ini += QStringLiteral("DecorationFocus=%1\n").arg(rgbCsv(selBg));
        ini += QStringLiteral("DecorationHover=%1\n\n").arg(rgbCsv(hover));
    };

    addSection(QStringLiteral("Colors:Window"), winBg, winAlt, winFg);
    addSection(QStringLiteral("Colors:View"), viewBg, winAlt, viewFg);
    addSection(QStringLiteral("Colors:Button"), btnBg, mixColors(btnBg, winBg, 0.5), btnFg);
    addSection(QStringLiteral("Colors:Selection"), selBg, selBg.darker(110), selFg);
    addSection(QStringLiteral("Colors:Tooltip"), tipBg, tipBg, tipFg);
    addSection(QStringLiteral("Colors:Header"), winBg, winAlt, winFg);
    addSection(QStringLiteral("Colors:Complementary"), winBg, winAlt, winFg);

    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(ini.toUtf8());
        f.close();
        return path;
    }
    return {};
}

// Check whether a QML Qt Quick Controls style (such as org.kde.desktop from
// qqc2-desktop-style) is actually installed in the active Qt QML import paths.
// Inside an AppImage or on non-KDE distros, org.kde.desktop is usually absent;
// forcing QT_QUICK_CONTROLS_STYLE=org.kde.desktop in that case prevents QML
// from loading at all.
bool isQqcStyleAvailable(const QString &styleName) {
    if (styleName.compare(QStringLiteral("org.kde.desktop"), Qt::CaseInsensitive) != 0) {
        return true;
    }
    if (qEnvironmentVariableIsSet("APPIMAGE")) {
        // Only allow org.kde.desktop inside an AppImage if it is actually bundled inside APPDIR
        const QString appDir = qEnvironmentVariable("APPDIR");
        return !appDir.isEmpty() &&
               QFileInfo::exists(appDir + QStringLiteral("/usr/qml/org/kde/desktop/qmldir"));
    }

    QStringList qmlRoots;
    qmlRoots << QLibraryInfo::path(QLibraryInfo::QmlImportsPath);
    for (const char *envVar : {"QML_IMPORT_PATH", "QML2_IMPORT_PATH"}) {
        const QString val = qEnvironmentVariable(envVar);
        if (!val.isEmpty()) {
            qmlRoots << val.split(QDir::listSeparator(), Qt::SkipEmptyParts);
        }
    }
    for (const QString &root : qmlRoots) {
        if (QFileInfo::exists(root + QStringLiteral("/org/kde/desktop/qmldir"))) {
            return true;
        }
    }
    return false;
}

QString resolveAvailableQqcStyle(const QString &desired) {
    if (desired.isEmpty() || !isQqcStyleAvailable(desired)) {
        return QStringLiteral("Fusion");
    }
    return desired;
}

// Read the user's configured FreeDesktop icon theme from qt6ct or KDE config
// as a fallback when QIcon::themeName() is empty (common inside AppImages where
// host platformtheme plugins are not loaded).
QString detectUserIconTheme() {
    const QString qt6ctConf = QDir::homePath() + QStringLiteral("/.config/qt6ct/qt6ct.conf");
    if (QFileInfo::exists(qt6ctConf)) {
        QSettings s(qt6ctConf, QSettings::IniFormat);
        const QString t = s.value(QStringLiteral("Appearance/icon_theme")).toString().trimmed();
        if (!t.isEmpty()) return t;
    }
    const QString kdeGlobals = QDir::homePath() + QStringLiteral("/.config/kdeglobals");
    if (QFileInfo::exists(kdeGlobals)) {
        QSettings s(kdeGlobals, QSettings::IniFormat);
        const QString t = s.value(QStringLiteral("Icons/Theme")).toString().trimmed();
        if (!t.isEmpty()) return t;
    }
    return {};
}

// Parse a color value from a KDE .colors / kdeglobals INI file.
// Handles both "#rrggbb" / "#aarrggbb" and comma-separated "r,g,b[,a]" (which QSettings
// returns as a QStringList).
QColor parseIniColor(const QVariant &val, const QColor &fallback = QColor()) {
    if (!val.isValid()) return fallback;
    if (val.metaType().id() == QMetaType::QStringList) {
        const QStringList parts = val.toStringList();
        if (parts.size() >= 3) {
            bool ok0 = false, ok1 = false, ok2 = false;
            const int r = parts[0].trimmed().toInt(&ok0);
            const int g = parts[1].trimmed().toInt(&ok1);
            const int b = parts[2].trimmed().toInt(&ok2);
            if (ok0 && ok1 && ok2) {
                int a = 255;
                if (parts.size() >= 4) {
                    bool ok3 = false;
                    const int parsedA = parts[3].trimmed().toInt(&ok3);
                    if (ok3) a = parsedA;
                }
                return QColor(std::clamp(r, 0, 255), std::clamp(g, 0, 255),
                              std::clamp(b, 0, 255), std::clamp(a, 0, 255));
            }
        }
        return fallback;
    }
    const QString s = val.toString().trimmed();
    if (s.isEmpty()) return fallback;
    if (s.contains(QLatin1Char(','))) {
        return parseIniColor(QVariant(s.split(QLatin1Char(','))), fallback);
    }
    QColor c(s);
    return c.isValid() ? c : fallback;
}

// Load a QPalette from a qt6ct native .conf color scheme ([ColorScheme] active_colors=...).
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
        const int n = std::min(int(list.size()), int(std::size(kRoles)));
        for (int i = 0; i < n; ++i) {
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

// Load a QPalette from a KDE .colors file (e.g. Matugen.colors) or ~/.config/kdeglobals.
bool loadKdeColorsPalette(const QString &path, QPalette &out) {
    if (!QFileInfo::exists(path)) return false;
    QSettings s(path, QSettings::IniFormat);

    const QColor winBg = parseIniColor(s.value(QStringLiteral("Colors:Window/BackgroundNormal")));
    const QColor winFg = parseIniColor(s.value(QStringLiteral("Colors:Window/ForegroundNormal")));
    if (!winBg.isValid() || !winFg.isValid()) return false;

    const bool dark = luminance(winBg) < 0.45;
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
        luminance(selBg) > 0.55 ? QColor(QStringLiteral("#111114")) : QColor(Qt::white));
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

// Inside an AppImage where host qt6ct/KDE platformtheme plugins cannot be loaded,
// read the user's plain-text qt6ct.conf / kdeglobals to recover their desktop color
// palette and font so System (Native) matches their desktop instead of stock light Fusion.
bool loadDesktopFallbackAppearance(QPalette &outPal, QFont &outFont, bool &gotFont) {
    bool gotPal = false;
    gotFont = false;

    const QString qt6ctConf = QDir::homePath() + QStringLiteral("/.config/qt6ct/qt6ct.conf");
    if (QFileInfo::exists(qt6ctConf)) {
        QSettings s(qt6ctConf, QSettings::IniFormat);
        const bool customPal = s.value(QStringLiteral("Appearance/custom_palette"), false).toBool();
        const QString schemePath = s.value(QStringLiteral("Appearance/color_scheme_path")).toString().trimmed();
        if (customPal && !schemePath.isEmpty() && QFileInfo::exists(schemePath)) {
            gotPal = loadKdeColorsPalette(schemePath, outPal)
                  || loadQt6ctConfPalette(schemePath, outPal);
        }

        // qt6ct stores serialized QFont strings (with commas, so QSettings may split into QStringList)
        const QVariant fontVar = s.value(QStringLiteral("Fonts/general"));
        const QString fontStr = (fontVar.metaType().id() == QMetaType::QStringList)
            ? fontVar.toStringList().join(QLatin1Char(','))
            : fontVar.toString();
        if (!fontStr.trimmed().isEmpty()) {
            QFont f;
            if (f.fromString(fontStr.trimmed()) && !f.family().isEmpty()) {
                outFont = f;
                gotFont = true;
            }
        }
    }

    const QString kdeGlobals = QDir::homePath() + QStringLiteral("/.config/kdeglobals");
    if (QFileInfo::exists(kdeGlobals)) {
        if (!gotPal) {
            gotPal = loadKdeColorsPalette(kdeGlobals, outPal);
        }
        if (!gotFont) {
            QSettings s(kdeGlobals, QSettings::IniFormat);
            const QVariant fontVar = s.value(QStringLiteral("General/font"));
            const QString fontStr = (fontVar.metaType().id() == QMetaType::QStringList)
                ? fontVar.toStringList().join(QLatin1Char(','))
                : fontVar.toString();
            if (!fontStr.trimmed().isEmpty()) {
                QFont f;
                if (f.fromString(fontStr.trimmed()) && !f.family().isEmpty()) {
                    outFont = f;
                    gotFont = true;
                }
            }
        }
    }

    return gotPal;
}

// Ensure QIcon searches standard FreeDesktop icon directories on Linux even when no
// full Unix platformtheme plugin (qt6ct/kde/gtk3) populated IconThemeSearchPaths.
void ensureIconThemeSearchPaths() {
    QStringList paths = QIcon::themeSearchPaths();
    auto addIfMissing = [&](const QString &p) {
        if (!p.isEmpty() && !paths.contains(p)) {
            paths.append(p);
        }
    };

    addIfMissing(QDir::homePath() + QStringLiteral("/.local/share/icons"));
    addIfMissing(QDir::homePath() + QStringLiteral("/.icons"));

    const QString xdgData = qEnvironmentVariable("XDG_DATA_DIRS");
    if (!xdgData.isEmpty()) {
        for (const QString &dir : xdgData.split(QDir::listSeparator(), Qt::SkipEmptyParts)) {
            const QString iconDir = QDir::cleanPath(dir + QStringLiteral("/icons"));
            if (QFileInfo::exists(iconDir)) addIfMissing(iconDir);
        }
    }

    addIfMissing(QStringLiteral("/usr/local/share/icons"));
    addIfMissing(QStringLiteral("/usr/share/icons"));
    addIfMissing(QStringLiteral(":/icons"));
    QIcon::setThemeSearchPaths(paths);
}

}  // namespace

void ThemeManager::prepareStartupStyle(const QString &overrideThemeId) {
    QString targetId = overrideThemeId.trimmed();
    if (targetId.isEmpty()) {
        QSettings s(QStringLiteral("linux-keyboards"), QStringLiteral("Linux Keyboards"));
        targetId = s.value(QStringLiteral("appearance/theme"), QStringLiteral("system")).toString().trimmed();
    }

    QString desiredQqc = QStringLiteral("org.kde.desktop");
    QString desiredScheme = QStringLiteral("auto");
    QString desiredAccent;
    bool explicitTheme = !targetId.isEmpty() && targetId != QLatin1String("system");

    if (explicitTheme) {
        auto tryFile = [&](const QString &path) -> bool {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) return false;
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
            if (!doc.isObject()) return false;
            const QJsonObject root = doc.object();
            const QString id = root.value(QStringLiteral("id")).toString().trimmed();
            if (!id.isEmpty() && id != targetId) return false;
            const QString qqc = root.value(QStringLiteral("qqcStyle")).toString().trimmed();
            if (!qqc.isEmpty()) desiredQqc = qqc;
            desiredScheme = root.value(QStringLiteral("colorScheme")).toString(QStringLiteral("auto")).trimmed().toLower();
            desiredAccent = root.value(QStringLiteral("colors")).toObject().value(QStringLiteral("Highlight")).toString().trimmed();
            return true;
        };

        const QString userBase = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                               + QStringLiteral("/linux-keyboards/Linux Keyboards/themes/");
        bool found = tryFile(userBase + targetId + QStringLiteral("/theme.json"))
                  || tryFile(userBase + targetId + QStringLiteral(".json"))
                  || tryFile(QStringLiteral(":/resources/themes/") + targetId + QStringLiteral(".json"));
        (void)found;
    }

    desiredQqc = resolveAvailableQqcStyle(desiredQqc);

    // For System (Native), respect any externally set QT_QUICK_CONTROLS_STYLE
    // only if that style is actually available in the active Qt QML import path
    // (otherwise an exported org.kde.desktop crashes AppImages / non-KDE setups).
    const QString envQqc = qEnvironmentVariable("QT_QUICK_CONTROLS_STYLE").trimmed();
    if (explicitTheme || envQqc.isEmpty() || !isQqcStyleAvailable(envQqc)) {
        qputenv("QT_QUICK_CONTROLS_STYLE", desiredQqc.toUtf8());
    }
    if (desiredQqc.compare(QStringLiteral("org.kde.desktop"), Qt::CaseInsensitive) == 0) {
        qputenv("QT_QUICK_CONTROLS_FALLBACK_STYLE", "Fusion");
    } else {
        qunsetenv("QT_QUICK_CONTROLS_FALLBACK_STYLE");
    }

    if (desiredQqc.compare(QStringLiteral("Universal"), Qt::CaseInsensitive) == 0) {
        qputenv("QT_QUICK_CONTROLS_UNIVERSAL_THEME",
                desiredScheme == QLatin1String("light") ? "Light" : "Dark");
        if (!desiredAccent.isEmpty()) {
            qputenv("QT_QUICK_CONTROLS_UNIVERSAL_ACCENT", desiredAccent.toUtf8());
        }
    } else {
        qunsetenv("QT_QUICK_CONTROLS_UNIVERSAL_THEME");
        qunsetenv("QT_QUICK_CONTROLS_UNIVERSAL_ACCENT");
    }

    if (desiredQqc.compare(QStringLiteral("Material"), Qt::CaseInsensitive) == 0) {
        qputenv("QT_QUICK_CONTROLS_MATERIAL_THEME",
                desiredScheme == QLatin1String("light") ? "Light" : "Dark");
        qputenv("QT_QUICK_CONTROLS_MATERIAL_VARIANT", "Dense");
        if (!desiredAccent.isEmpty()) {
            qputenv("QT_QUICK_CONTROLS_MATERIAL_ACCENT", desiredAccent.toUtf8());
        }
    } else {
        qunsetenv("QT_QUICK_CONTROLS_MATERIAL_THEME");
        qunsetenv("QT_QUICK_CONTROLS_MATERIAL_VARIANT");
        qunsetenv("QT_QUICK_CONTROLS_MATERIAL_ACCENT");
    }
}

ThemeManager::ThemeManager(const QString &overrideThemeId, QObject *parent) : QObject(parent) {
    ensureIconThemeSearchPaths();

    if (auto *app = qobject_cast<QApplication *>(QCoreApplication::instance())) {
        if (app->style()) systemStyleName_ = app->style()->objectName();
        systemPalette_ = app->palette();
        systemColorSchemePath_ = app->property("KDE_COLOR_SCHEME_PATH");
        systemFont_ = app->font();
        systemFontFamily_ = systemFont_.family();
    }

    if (qEnvironmentVariableIsSet("APPIMAGE")) {
        QPalette desktopPal;
        QFont desktopFont;
        bool gotFont = false;
        if (loadDesktopFallbackAppearance(desktopPal, desktopFont, gotFont)) {
            systemPalette_ = desktopPal;
            systemHasCustomPalette_ = true;
        }
        if (gotFont) {
            systemFont_ = desktopFont;
            systemFontFamily_ = desktopFont.family();
            systemHasCustomFont_ = true;
        }
    }

    systemIconTheme_ = QIcon::themeName();
    if (systemIconTheme_.isEmpty()) {
        systemIconTheme_ = detectUserIconTheme();
    }

    scanIconThemes();
    scanThemes();

    const bool hasOverride = !overrideThemeId.trimmed().isEmpty();
    const QString initialId = hasOverride
        ? overrideThemeId.trimmed()
        : QSettings().value(QStringLiteral("appearance/theme"), QStringLiteral("system")).toString();

    const ThemeDef *chosen = nullptr;
    for (const auto &t : themes_) {
        if (t.id == initialId) {
            chosen = &t;
            break;
        }
    }
    if (!chosen && !themes_.empty()) chosen = &themes_.front();
    if (chosen) applyThemeInternal(*chosen, !hasOverride, true);
}

void ThemeManager::restartApp() const {
    QSettings().sync();
    // Inside an AppImage, applicationFilePath() points into the temporary FUSE mount
    // (/tmp/.mount_...) which vanishes on exit. Relaunch $APPIMAGE instead.
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    const QString exe = (!appImage.isEmpty() && QFileInfo::exists(appImage))
        ? appImage
        : QCoreApplication::applicationFilePath();
    QStringList args = QCoreApplication::arguments();
    if (!args.isEmpty()) args.removeFirst();

    QProcess proc;
    proc.setProgram(exe);
    proc.setArguments(args);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("QT_QUICK_CONTROLS_STYLE"));
    env.remove(QStringLiteral("QT_QUICK_CONTROLS_FALLBACK_STYLE"));
    env.remove(QStringLiteral("QT_QUICK_CONTROLS_UNIVERSAL_THEME"));
    env.remove(QStringLiteral("QT_QUICK_CONTROLS_UNIVERSAL_ACCENT"));
    env.remove(QStringLiteral("QT_QUICK_CONTROLS_MATERIAL_THEME"));
    env.remove(QStringLiteral("QT_QUICK_CONTROLS_MATERIAL_VARIANT"));
    env.remove(QStringLiteral("QT_QUICK_CONTROLS_MATERIAL_ACCENT"));
    proc.setProcessEnvironment(env);
    proc.startDetached();
    QCoreApplication::quit();
}

QString ThemeManager::themesDir() const {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
                      + QStringLiteral("/themes");
    QDir().mkpath(dir);
    return dir;
}

void ThemeManager::openThemesFolder() const {
    QDesktopServices::openUrl(QUrl::fromLocalFile(themesDir()));
}

QString ThemeManager::currentThemeName() const {
    for (const auto &t : themes_) {
        if (t.id == currentId_) return t.name;
    }
    return QStringLiteral("System (Native)");
}

QVariantList ThemeManager::themes() const {
    QVariantList out;
    for (const auto &t : themes_) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), t.id);
        m.insert(QStringLiteral("name"), t.name);
        m.insert(QStringLiteral("author"), t.author);
        m.insert(QStringLiteral("description"), t.description);
        m.insert(QStringLiteral("isBuiltIn"), t.isBuiltIn);
        m.insert(QStringLiteral("isSystem"), t.isSystem);
        m.insert(QStringLiteral("classicBevel"), t.classicBevel);
        m.insert(QStringLiteral("qqcStyle"), t.qqcStyle.isEmpty() ? QStringLiteral("org.kde.desktop") : t.qqcStyle);

        // Preview swatch colors for the Appearance grid
        const QColor pWin = t.isSystem ? systemPalette_.color(QPalette::Window) : t.window;
        const QColor pBase = t.isSystem ? systemPalette_.color(QPalette::Base) : t.base;
        const QColor pSide = t.isSystem
                                 ? mixColors(pWin, pBase, 0.58)
                                 : (t.sidebar.isValid() ? t.sidebar : mixColors(pWin, pBase, 0.58));
        const QColor pStage = t.isSystem
                                  ? mixColors(pWin, systemPalette_.color(QPalette::Dark), 0.20)
                                  : (t.stageTop.isValid() ? t.stageTop : mixColors(pWin, t.dark.isValid() ? t.dark : pWin.darker(125), 0.20));
        const QColor pAccent = t.isSystem ? systemPalette_.color(QPalette::Highlight) : t.highlight;
        const QColor pText = t.isSystem ? systemPalette_.color(QPalette::WindowText) : t.windowText;

        m.insert(QStringLiteral("previewWindow"), pWin.name());
        m.insert(QStringLiteral("previewSidebar"), pSide.name());
        m.insert(QStringLiteral("previewStage"), pStage.name());
        m.insert(QStringLiteral("previewAccent"), pAccent.name());
        m.insert(QStringLiteral("previewText"), pText.name());
        out << m;
    }
    return out;
}

bool ThemeManager::parseThemeJson(const QString &filePath, bool isBuiltIn, ThemeDef &out) const {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) return false;

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return false;

    const QJsonObject root = doc.object();
    const QFileInfo fi(filePath);

    out = ThemeDef{};
    out.isBuiltIn = isBuiltIn;
    out.id = root.value(QStringLiteral("id")).toString().trimmed();
    if (out.id.isEmpty()) {
        // Use parent directory name for themes/<id>/theme.json, else filename stem
        if (fi.fileName().compare(QStringLiteral("theme.json"), Qt::CaseInsensitive) == 0) {
            out.id = fi.dir().dirName();
        } else {
            out.id = fi.completeBaseName();
        }
    }
    if (out.id.isEmpty() || out.id == QLatin1String("system")) return false;

    out.name = root.value(QStringLiteral("name")).toString().trimmed();
    if (out.name.isEmpty()) out.name = out.id;
    out.author = root.value(QStringLiteral("author")).toString().trimmed();
    out.description = root.value(QStringLiteral("description")).toString().trimmed();
    out.qstyle = root.value(QStringLiteral("qstyle")).toString(QStringLiteral("Fusion")).trimmed();
    out.qqcStyle = root.value(QStringLiteral("qqcStyle")).toString(QStringLiteral("org.kde.desktop")).trimmed();
    out.colorScheme = root.value(QStringLiteral("colorScheme")).toString(QStringLiteral("auto")).trimmed().toLower();
    out.sortOrder = root.value(QStringLiteral("order")).toInt(isBuiltIn ? 50 : 200);

    const QJsonObject colors = root.value(QStringLiteral("colors")).toObject();
    out.window = jsonColor(colors, QStringLiteral("Window"), QColor(QStringLiteral("#232629")));
    out.windowText = jsonColor(colors, QStringLiteral("WindowText"), QColor(QStringLiteral("#eff0f1")));
    out.base = jsonColor(colors, QStringLiteral("Base"), out.window.darker(115));
    out.alternateBase = jsonColor(colors, QStringLiteral("AlternateBase"), mixColors(out.base, out.window, 0.5));
    out.button = jsonColor(colors, QStringLiteral("Button"), mixColors(out.window, out.base, 0.35));
    out.buttonText = jsonColor(colors, QStringLiteral("ButtonText"), out.windowText);
    out.text = jsonColor(colors, QStringLiteral("Text"), out.windowText);
    out.brightText = jsonColor(colors, QStringLiteral("BrightText"), QColor(Qt::white));
    out.highlight = jsonColor(colors, QStringLiteral("Highlight"), QColor(QStringLiteral("#0a84ff")));
    out.highlightedText = jsonColor(
        colors, QStringLiteral("HighlightedText"),
        luminance(out.highlight) > 0.55 ? QColor(QStringLiteral("#111114")) : QColor(Qt::white));
    out.toolTipBase = jsonColor(colors, QStringLiteral("ToolTipBase"), out.base);
    out.toolTipText = jsonColor(colors, QStringLiteral("ToolTipText"), out.windowText);
    out.link = jsonColor(colors, QStringLiteral("Link"), out.highlight);
    out.dark = jsonColor(colors, QStringLiteral("Dark"), out.window.darker(150));
    out.mid = jsonColor(colors, QStringLiteral("Mid"), out.window.darker(120));
    out.light = jsonColor(colors, QStringLiteral("Light"), out.window.lighter(135));
    out.disabledText = jsonColor(colors, QStringLiteral("DisabledText"), withAlpha(out.windowText, 0.45));

    // Optional QML chrome & surface overrides
    const QJsonObject chrome = root.value(QStringLiteral("chrome")).toObject();
    out.sidebar = jsonColor(chrome, QStringLiteral("sidebar"));
    out.stageTop = jsonColor(chrome, QStringLiteral("stageTop"));
    out.stageBot = jsonColor(chrome, QStringLiteral("stageBot"));
    out.border = jsonColor(chrome, QStringLiteral("border"));
    out.borderSoft = jsonColor(chrome, QStringLiteral("borderSoft"));
    out.muted = jsonColor(chrome, QStringLiteral("muted"));
    out.radius = std::clamp(chrome.value(QStringLiteral("radius")).toInt(8), 0, 20);
    out.swatchRadius = std::clamp(chrome.value(QStringLiteral("swatchRadius")).toInt(15), 0, 15);
    out.classicBevel = chrome.value(QStringLiteral("classicBevel")).toBool(false);
    out.fontFamily = chrome.value(QStringLiteral("fontFamily")).toString().trimmed();

    return true;
}

void ThemeManager::scanThemes() {
    themes_.clear();

    // 0. System (Native) always comes first
    ThemeDef sys;
    sys.id = QStringLiteral("system");
    sys.name = QStringLiteral("System (Native)");
    sys.author = QStringLiteral("Desktop");
    sys.description = QStringLiteral("Follows your desktop theme (Darkly, Breeze, qt6ct, Matugen)");
    sys.qstyle = QStringLiteral("system");
    sys.qqcStyle = QStringLiteral("org.kde.desktop");
    sys.colorScheme = QStringLiteral("auto");
    sys.isBuiltIn = true;
    sys.isSystem = true;
    sys.sortOrder = 0;
    themes_.push_back(sys);

    // 1. Built-in themes from qrc:/resources/themes/
    QDir builtinDir(QStringLiteral(":/resources/themes"));
    const QStringList builtinFiles = builtinDir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    for (const QString &fn : builtinFiles) {
        ThemeDef def;
        if (parseThemeJson(builtinDir.filePath(fn), true, def)) {
            themes_.push_back(std::move(def));
        }
    }

    // 2. User themes from ~/.config/linux-keyboards/themes/
    // Supports both themes/<name>/theme.json (Prism Launcher style) and themes/<name>.json
    QDir userDir(themesDir());
    auto upsertUser = [this](ThemeDef def) {
        for (auto &existing : themes_) {
            if (existing.id == def.id && !existing.isSystem) {
                existing = std::move(def);
                return;
            }
        }
        themes_.push_back(std::move(def));
    };

    const QStringList subdirs = userDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &sub : subdirs) {
        const QString jsonPath = userDir.filePath(sub + QStringLiteral("/theme.json"));
        if (QFileInfo::exists(jsonPath)) {
            ThemeDef def;
            if (parseThemeJson(jsonPath, false, def)) upsertUser(std::move(def));
        }
    }
    const QStringList topFiles = userDir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    for (const QString &fn : topFiles) {
        ThemeDef def;
        if (parseThemeJson(userDir.filePath(fn), false, def)) upsertUser(std::move(def));
    }

    std::stable_sort(themes_.begin(), themes_.end(), [](const ThemeDef &a, const ThemeDef &b) {
        if (a.sortOrder != b.sortOrder) return a.sortOrder < b.sortOrder;
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });

    emit themesListChanged();
}

void ThemeManager::reloadThemes() {
    scanIconThemes();
    scanThemes();
    applyTheme(currentId_);
}

void ThemeManager::scanIconThemes() {
    QSet<QString> found;
    const QStringList roots = {
        QDir::homePath() + QStringLiteral("/.local/share/icons"),
        QDir::homePath() + QStringLiteral("/.icons"),
        QStringLiteral("/usr/local/share/icons"),
        QStringLiteral("/usr/share/icons"),
    };
    for (const QString &root : roots) {
        QDir d(root);
        if (!d.exists()) continue;
        const QStringList entries = d.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &name : entries) {
            if (name == QLatin1String("default") || name == QLatin1String("hicolor")) continue;
            const QString idx = d.filePath(name + QStringLiteral("/index.theme"));
            if (!QFileInfo::exists(idx)) continue;
            // Skip cursor-only themes (no Directories= key in index.theme)
            // Note: breeze/breeze-dark index.theme has many translated Comment[] lines before Directories=
            QFile f(idx);
            if (f.open(QIODevice::ReadOnly)) {
                const QByteArray data = f.read(65536);
                if (data.contains("Directories=")) {
                    found.insert(name);
                }
            }
        }
    }
    QStringList list = found.values();
    list.sort(Qt::CaseInsensitive);
    iconThemes_ = list;
}

void ThemeManager::applyEffectiveIconTheme() {
    ensureIconThemeSearchPaths();

    // Always configure a sensible fallback theme so KDE/FreeDesktop icon names
    // (configure, color-picker, dialog-ok-apply, etc.) resolve cleanly.
    const QStringList fallbacks = isDark_
        ? QStringList{QStringLiteral("breeze-dark"), QStringLiteral("breeze"),
                      QStringLiteral("Papirus-Dark"), QStringLiteral("Adwaita")}
        : QStringList{QStringLiteral("breeze"), QStringLiteral("breeze-dark"),
                      QStringLiteral("Papirus"), QStringLiteral("Adwaita")};
    for (const QString &fb : fallbacks) {
        if (iconThemes_.contains(fb)) {
            QIcon::setFallbackThemeName(fb);
            break;
        }
    }

    // Auto mode: match light/dark variant of the system icon theme if installed
    QString base = systemIconTheme_;
    if (base.endsWith(QStringLiteral("-Dark"), Qt::CaseInsensitive)) base.chop(5);
    else if (base.endsWith(QStringLiteral("-Light"), Qt::CaseInsensitive)) base.chop(6);
    else if (base.endsWith(QStringLiteral("-dark"), Qt::CaseInsensitive)) base.chop(5);
    else if (base.endsWith(QStringLiteral("-light"), Qt::CaseInsensitive)) base.chop(6);

    if (!base.isEmpty()) {
        const QStringList candidates = isDark_
            ? QStringList{base + QStringLiteral("-Dark"), base + QStringLiteral("-dark"), base}
            : QStringList{base + QStringLiteral("-Light"), base + QStringLiteral("-light"), base};
        for (const QString &c : candidates) {
            if (iconThemes_.contains(c)) {
                QIcon::setThemeName(c);
                return;
            }
        }
    }
    if (!systemIconTheme_.isEmpty()) {
        QIcon::setThemeName(systemIconTheme_);
        return;
    }

    // Last-resort fallback (e.g. AppImage with no platformtheme plugin and no qt6ct/kdeglobals):
    // pick a sensible installed icon theme matching the current light/dark polarity so
    // QML icon.name lookups still resolve instead of rendering blank.
    const QStringList preferred = isDark_
        ? QStringList{QStringLiteral("breeze-dark"), QStringLiteral("Papirus-Dark"),
                      QStringLiteral("Adwaita"), QStringLiteral("breeze"), QStringLiteral("Papirus")}
        : QStringList{QStringLiteral("breeze"), QStringLiteral("Papirus-Light"),
                      QStringLiteral("Papirus"), QStringLiteral("Adwaita"), QStringLiteral("breeze-dark")};
    for (const QString &cand : preferred) {
        if (iconThemes_.contains(cand)) {
            QIcon::setThemeName(cand);
            return;
        }
    }
    if (!iconThemes_.isEmpty()) {
        QIcon::setThemeName(iconThemes_.first());
    }
}

void ThemeManager::applyTheme(const QString &themeId) {
    const ThemeDef *chosen = nullptr;
    for (const auto &t : themes_) {
        if (t.id == themeId) {
            chosen = &t;
            break;
        }
    }
    if (!chosen && !themes_.empty()) chosen = &themes_.front();
    if (!chosen) return;
    applyThemeInternal(*chosen, true, false);
}

void ThemeManager::applyThemeInternal(const ThemeDef &def, bool persist, bool isStartup) {
    currentId_ = def.id;
    if (persist) {
        QSettings().setValue(QStringLiteral("appearance/theme"), currentId_);
    }

    const QString desiredQqc = resolveAvailableQqcStyle(
        def.qqcStyle.isEmpty() ? QStringLiteral("org.kde.desktop") : def.qqcStyle);
    const QString desiredScheme = def.colorScheme.isEmpty() ? QStringLiteral("auto") : def.colorScheme;

    if (isStartup) {
        if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
            QQuickStyle::setStyle(desiredQqc);
            QQuickStyle::setFallbackStyle(QStringLiteral("Fusion"));
        }
        loadedQqcStyle_ = QQuickStyle::name().isEmpty() ? desiredQqc : QQuickStyle::name();
        loadedColorScheme_ = desiredScheme;
        restartRequired_ = false;

        if (desiredQqc.compare(QStringLiteral("Universal"), Qt::CaseInsensitive) == 0) {
            qputenv("QT_QUICK_CONTROLS_UNIVERSAL_THEME",
                    desiredScheme == QLatin1String("light") ? "Light" : "Dark");
            if (def.highlight.isValid()) {
                qputenv("QT_QUICK_CONTROLS_UNIVERSAL_ACCENT", def.highlight.name().toUtf8());
            }
        } else if (desiredQqc.compare(QStringLiteral("Material"), Qt::CaseInsensitive) == 0) {
            qputenv("QT_QUICK_CONTROLS_MATERIAL_THEME",
                    desiredScheme == QLatin1String("light") ? "Light" : "Dark");
            if (def.highlight.isValid()) {
                qputenv("QT_QUICK_CONTROLS_MATERIAL_ACCENT", def.highlight.name().toUtf8());
            }
        }
    } else {
        const bool styleDiffers = loadedQqcStyle_.compare(desiredQqc, Qt::CaseInsensitive) != 0;
        const bool envSchemeStyle =
            loadedQqcStyle_.compare(QStringLiteral("Universal"), Qt::CaseInsensitive) == 0 ||
            loadedQqcStyle_.compare(QStringLiteral("Material"), Qt::CaseInsensitive) == 0;
        restartRequired_ = styleDiffers || (envSchemeStyle && loadedColorScheme_ != desiredScheme);
    }

    auto *app = qobject_cast<QApplication *>(QCoreApplication::instance());

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (app && app->styleHints()) {
        if (desiredScheme == QLatin1String("dark")) {
            app->styleHints()->setColorScheme(Qt::ColorScheme::Dark);
        } else if (desiredScheme == QLatin1String("light")) {
            app->styleHints()->setColorScheme(Qt::ColorScheme::Light);
        } else {
            app->styleHints()->unsetColorScheme();
        }
    }
#endif

    if (def.isSystem) {
        if (app) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
            if (systemHasCustomPalette_ && app->styleHints()) {
                app->styleHints()->setColorScheme(
                    luminance(systemPalette_.color(QPalette::Window)) < 0.45
                        ? Qt::ColorScheme::Dark
                        : Qt::ColorScheme::Light);
            }
#endif
            app->setProperty("KDE_COLOR_SCHEME_PATH", systemColorSchemePath_);
            if (!systemStyleName_.isEmpty()) {
                if (QStyle *st = QStyleFactory::create(systemStyleName_)) {
                    app->setStyle(st);
                }
            }
            app->setPalette(systemPalette_);
            if (systemHasCustomFont_) {
                app->setFont(systemFont_);
            } else {
                QFont f = app->font();
                if (!systemFontFamily_.isEmpty()) f.setFamily(systemFontFamily_);
                app->setFont(f);
            }
        }
        activePalette_ = app ? app->palette() : systemPalette_;
        computeTokensFromPalette(activePalette_, nullptr);
    } else {
        QPalette pal;
        pal.setColor(QPalette::Window, def.window);
        pal.setColor(QPalette::WindowText, def.windowText);
        pal.setColor(QPalette::Base, def.base);
        pal.setColor(QPalette::AlternateBase, def.alternateBase);
        pal.setColor(QPalette::Button, def.button);
        pal.setColor(QPalette::ButtonText, def.buttonText);
        pal.setColor(QPalette::Text, def.text);
        pal.setColor(QPalette::BrightText, def.brightText);
        pal.setColor(QPalette::Highlight, def.highlight);
        pal.setColor(QPalette::HighlightedText, def.highlightedText);
        pal.setColor(QPalette::ToolTipBase, def.toolTipBase);
        pal.setColor(QPalette::ToolTipText, def.toolTipText);
        pal.setColor(QPalette::Link, def.link);
        pal.setColor(QPalette::LinkVisited, def.link.darker(115));
        pal.setColor(QPalette::Dark, def.dark);
        pal.setColor(QPalette::Mid, def.mid);
        pal.setColor(QPalette::Midlight, mixColors(def.button, def.light, 0.5));
        pal.setColor(QPalette::Light, def.light);
        pal.setColor(QPalette::Shadow, def.dark.darker(140));
        pal.setColor(QPalette::PlaceholderText, withAlpha(def.text, 0.45));

        pal.setColor(QPalette::Disabled, QPalette::WindowText, def.disabledText);
        pal.setColor(QPalette::Disabled, QPalette::Text, def.disabledText);
        pal.setColor(QPalette::Disabled, QPalette::ButtonText, def.disabledText);
        pal.setColor(QPalette::Disabled, QPalette::Highlight, def.mid);
        pal.setColor(QPalette::Disabled, QPalette::HighlightedText, def.disabledText);

        if (app) {
            const QString schemePath = writeKdeColorScheme(def.id, def.name, pal);
            if (!schemePath.isEmpty()) {
                app->setProperty("KDE_COLOR_SCHEME_PATH", schemePath);
            }
            QString targetStyle = def.qstyle;
            if (targetStyle.compare(QStringLiteral("system"), Qt::CaseInsensitive) == 0) {
                targetStyle = systemStyleName_;
            }
            if (!targetStyle.isEmpty()) {
                QStyle *st = QStyleFactory::create(targetStyle);
                if (!st) st = QStyleFactory::create(QStringLiteral("Fusion"));
                if (st) app->setStyle(st);
            }
            app->setPalette(pal);

            QFont f = app->font();
            if (!def.fontFamily.isEmpty()) f.setFamily(def.fontFamily);
            else if (!systemFontFamily_.isEmpty()) f.setFamily(systemFontFamily_);
            app->setFont(f);
        }

        activePalette_ = pal;
        computeTokensFromPalette(pal, &def);
    }

    applyEffectiveIconTheme();
    emit themeChanged();
}

void ThemeManager::computeTokensFromPalette(const QPalette &pal, const ThemeDef *def) {
    colWindow_ = pal.color(QPalette::Window);
    colText_ = pal.color(QPalette::WindowText);
    colBase_ = pal.color(QPalette::Base);
    colAlternateBase_ = pal.color(QPalette::AlternateBase);
    colButton_ = pal.color(QPalette::Button);
    colButtonText_ = pal.color(QPalette::ButtonText);
    colDark_ = pal.color(QPalette::Dark);
    colMid_ = pal.color(QPalette::Mid);
    colLight_ = pal.color(QPalette::Light);
    colAccent_ = pal.color(QPalette::Highlight);
    colOnAccent_ = pal.color(QPalette::HighlightedText);
    colToolTipBase_ = pal.color(QPalette::ToolTipBase);
    colToolTipText_ = pal.color(QPalette::ToolTipText);
    colLink_ = pal.color(QPalette::Link);
    colDisabledText_ = pal.color(QPalette::Disabled, QPalette::Text);
    isDark_ = luminance(colWindow_) < 0.45;

    if (def) {
        colBorder_ = def->border.isValid() ? def->border : withAlpha(colText_, isDark_ ? 0.16 : 0.18);
        colBorderSoft_ = def->borderSoft.isValid() ? def->borderSoft : withAlpha(colText_, isDark_ ? 0.09 : 0.10);
        colMuted_ = def->muted.isValid() ? def->muted : withAlpha(colText_, 0.58);
        colSidebar_ = def->sidebar.isValid() ? def->sidebar : mixColors(colWindow_, colBase_, 0.58);
        colStageTop_ = def->stageTop.isValid() ? def->stageTop : mixColors(colWindow_, colDark_, 0.12);
        colStageBot_ = def->stageBot.isValid() ? def->stageBot : mixColors(colWindow_, colDark_, 0.28);
        radius_ = def->radius;
        swatchRadius_ = def->swatchRadius;
        classicBevel_ = def->classicBevel;
        fontFamily_ = def->fontFamily;
    } else {
        colBorder_ = withAlpha(colText_, 0.14);
        colBorderSoft_ = withAlpha(colText_, 0.08);
        colMuted_ = withAlpha(colText_, 0.56);
        colSidebar_ = mixColors(colWindow_, colBase_, 0.58);
        colStageTop_ = mixColors(colWindow_, colDark_, 0.12);
        colStageBot_ = mixColors(colWindow_, colDark_, 0.28);
        radius_ = 8;
        swatchRadius_ = 15;
        classicBevel_ = false;
        fontFamily_.clear();
    }
}
