// Application theme manager supporting built-in and user-installed JSON themes
// (Prism Launcher / RPCS3 style), live QStyle + QPalette switching, and QML chrome tokens.
#pragma once

#include <QColor>
#include <QFont>
#include <QObject>
#include <QPalette>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <vector>

class ThemeManager : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString currentThemeId READ currentThemeId NOTIFY themeChanged)
    Q_PROPERTY(QString currentThemeName READ currentThemeName NOTIFY themeChanged)
    Q_PROPERTY(QVariantList themes READ themes NOTIFY themesListChanged)
    Q_PROPERTY(QPalette palette READ activePalette NOTIFY themeChanged)
    Q_PROPERTY(bool restartRequired READ restartRequired NOTIFY themeChanged)
    Q_PROPERTY(QString activeQqcStyle READ activeQqcStyle NOTIFY themeChanged)

    // Reactive QML surface & palette tokens (automatically fall back to system QPalette)
    Q_PROPERTY(QColor colWindow READ colWindow NOTIFY themeChanged)
    Q_PROPERTY(QColor colText READ colText NOTIFY themeChanged)
    Q_PROPERTY(QColor colBase READ colBase NOTIFY themeChanged)
    Q_PROPERTY(QColor colAlternateBase READ colAlternateBase NOTIFY themeChanged)
    Q_PROPERTY(QColor colButton READ colButton NOTIFY themeChanged)
    Q_PROPERTY(QColor colButtonText READ colButtonText NOTIFY themeChanged)
    Q_PROPERTY(QColor colDark READ colDark NOTIFY themeChanged)
    Q_PROPERTY(QColor colMid READ colMid NOTIFY themeChanged)
    Q_PROPERTY(QColor colLight READ colLight NOTIFY themeChanged)
    Q_PROPERTY(QColor colAccent READ colAccent NOTIFY themeChanged)
    Q_PROPERTY(QColor colOnAccent READ colOnAccent NOTIFY themeChanged)
    Q_PROPERTY(QColor colToolTipBase READ colToolTipBase NOTIFY themeChanged)
    Q_PROPERTY(QColor colToolTipText READ colToolTipText NOTIFY themeChanged)
    Q_PROPERTY(QColor colLink READ colLink NOTIFY themeChanged)
    Q_PROPERTY(QColor colDisabledText READ colDisabledText NOTIFY themeChanged)
    Q_PROPERTY(QColor colBorder READ colBorder NOTIFY themeChanged)
    Q_PROPERTY(QColor colBorderSoft READ colBorderSoft NOTIFY themeChanged)
    Q_PROPERTY(QColor colMuted READ colMuted NOTIFY themeChanged)
    Q_PROPERTY(QColor colSidebar READ colSidebar NOTIFY themeChanged)
    Q_PROPERTY(QColor colStageTop READ colStageTop NOTIFY themeChanged)
    Q_PROPERTY(QColor colStageBot READ colStageBot NOTIFY themeChanged)

    // Structural / chrome tokens for distinct eras (Win9x bevels, Win10 crisp, Win11 rounded, etc.)
    Q_PROPERTY(int radius READ radius NOTIFY themeChanged)
    Q_PROPERTY(int swatchRadius READ swatchRadius NOTIFY themeChanged)
    Q_PROPERTY(bool classicBevel READ classicBevel NOTIFY themeChanged)
    Q_PROPERTY(bool isDark READ isDark NOTIFY themeChanged)
    Q_PROPERTY(QString fontFamily READ fontFamily NOTIFY themeChanged)

public:
    // Must be called BEFORE QApplication is constructed so Qt Quick Controls
    // loads the selected QQC2 style (FluentWinUI3, Universal, org.kde.desktop, etc.).
    static void prepareStartupStyle(const QString &overrideThemeId = QString());

    explicit ThemeManager(const QString &overrideThemeId = QString(), QObject *parent = nullptr);

    QString currentThemeId() const { return currentId_; }
    QString currentThemeName() const;
    QVariantList themes() const;
    QPalette activePalette() const { return activePalette_; }
    bool restartRequired() const { return restartRequired_; }
    QString activeQqcStyle() const { return loadedQqcStyle_; }

    QColor colWindow() const { return colWindow_; }
    QColor colText() const { return colText_; }
    QColor colBase() const { return colBase_; }
    QColor colAlternateBase() const { return colAlternateBase_; }
    QColor colButton() const { return colButton_; }
    QColor colButtonText() const { return colButtonText_; }
    QColor colDark() const { return colDark_; }
    QColor colMid() const { return colMid_; }
    QColor colLight() const { return colLight_; }
    QColor colAccent() const { return colAccent_; }
    QColor colOnAccent() const { return colOnAccent_; }
    QColor colToolTipBase() const { return colToolTipBase_; }
    QColor colToolTipText() const { return colToolTipText_; }
    QColor colLink() const { return colLink_; }
    QColor colDisabledText() const { return colDisabledText_; }
    QColor colBorder() const { return colBorder_; }
    QColor colBorderSoft() const { return colBorderSoft_; }
    QColor colMuted() const { return colMuted_; }
    QColor colSidebar() const { return colSidebar_; }
    QColor colStageTop() const { return colStageTop_; }
    QColor colStageBot() const { return colStageBot_; }

    int radius() const { return radius_; }
    int swatchRadius() const { return swatchRadius_; }
    bool classicBevel() const { return classicBevel_; }
    bool isDark() const { return isDark_; }
    QString fontFamily() const { return fontFamily_; }

    Q_INVOKABLE void applyTheme(const QString &themeId);
    Q_INVOKABLE void reloadThemes();
    Q_INVOKABLE QString themesDir() const;
    Q_INVOKABLE void openThemesFolder() const;
    Q_INVOKABLE void restartApp() const;

signals:
    void themeChanged();
    void themesListChanged();

private:
    struct ThemeDef {
        QString id;
        QString name;
        QString author;
        QString description;
        QString qstyle;          // "system", "Fusion", "Windows"
        QString qqcStyle;        // "org.kde.desktop" (default), "FluentWinUI3", "Universal", "Material"
        QString colorScheme;     // "auto", "dark", "light"
        bool isBuiltIn = true;
        bool isSystem = false;
        int sortOrder = 100;

        // Palette colors
        QColor window;
        QColor windowText;
        QColor base;
        QColor alternateBase;
        QColor button;
        QColor buttonText;
        QColor text;
        QColor brightText;
        QColor highlight;
        QColor highlightedText;
        QColor toolTipBase;
        QColor toolTipText;
        QColor link;
        QColor dark;
        QColor mid;
        QColor light;
        QColor disabledText;

        // Optional QML surface overrides
        QColor sidebar;
        QColor stageTop;
        QColor stageBot;
        QColor border;
        QColor borderSoft;
        QColor muted;

        // Chrome tokens
        int radius = 8;
        int swatchRadius = 15;
        bool classicBevel = false;
        QString fontFamily;
    };

    void scanThemes();
    void scanIconThemes();
    void applyEffectiveIconTheme();
    bool parseThemeJson(const QString &filePath, bool isBuiltIn, ThemeDef &out) const;
    void applyThemeInternal(const ThemeDef &def, bool persist, bool isStartup);
    QPalette paletteForTheme(const ThemeDef &def) const;
    void computeTokensFromPalette(const QPalette &pal, const ThemeDef *def);

    QString systemStyleName_;
    QPalette systemPalette_;
    QPalette activePalette_;
    QVariant systemColorSchemePath_;
    QString systemFontFamily_;
    QFont systemFont_;
    bool systemHasCustomFont_ = false;
    bool systemHasCustomPalette_ = false;
    QString systemIconTheme_;

    std::vector<ThemeDef> themes_;
    QStringList iconThemes_;
    QString currentId_ = QStringLiteral("system");
    QString loadedQqcStyle_ = QStringLiteral("org.kde.desktop");
    QString loadedColorScheme_;
    bool restartRequired_ = false;

    QColor colWindow_;
    QColor colText_;
    QColor colBase_;
    QColor colAlternateBase_;
    QColor colButton_;
    QColor colButtonText_;
    QColor colDark_;
    QColor colMid_;
    QColor colLight_;
    QColor colAccent_;
    QColor colOnAccent_;
    QColor colToolTipBase_;
    QColor colToolTipText_;
    QColor colLink_;
    QColor colDisabledText_;
    QColor colBorder_;
    QColor colBorderSoft_;
    QColor colMuted_;
    QColor colSidebar_;
    QColor colStageTop_;
    QColor colStageBot_;

    int radius_ = 8;
    int swatchRadius_ = 15;
    bool classicBevel_ = false;
    bool isDark_ = true;
    QString fontFamily_;
};
