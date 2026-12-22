import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root
    title: "Settings"
    modal: true
    anchors.centerIn: parent
    width: Math.min((parent ? parent.width : 900) - 64, 740)
    height: Math.min((parent ? parent.height : 650) - 64, 540)
    leftPadding: 20; rightPadding: 20; topPadding: 8; bottomPadding: 16
    standardButtons: Dialog.Close

    property color colBase: "#222222"
    property color colBorder: "#444444"
    property color colBorderSoft: "#333333"
    property color colMuted: "#888888"
    property color colAccent: "#0a84ff"
    property real uiRadius: 8
    property bool appBusy: false

    property int pageIndex: 0
    property var hidList: []

    signal toastRequested(string message, bool isError)
    signal openPresetLabRequested()
    signal saveSessionRequested()

    function alpha(c, a) { return Qt.rgba(c.r, c.g, c.b, a); }

    onOpened: hidList = bridge.detectedHidDevices()

    header: Label {
        text: root.title
        font.bold: true; font.pixelSize: 15
        leftPadding: 20; rightPadding: 20; topPadding: 16; bottomPadding: 6
    }

    component HDivider: Rectangle {
        Layout.fillWidth: true; height: 1; color: root.colBorderSoft
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // Left category rail
        ColumnLayout {
            Layout.preferredWidth: 158
            Layout.minimumWidth: 158
            Layout.maximumWidth: 158
            Layout.fillHeight: true
            Layout.rightMargin: 12
            spacing: 4

            Repeater {
                model: [
                    { title: "General", icon: "preferences-system" },
                    { title: "Appearance", icon: "preferences-desktop-theme" },
                    { title: "Display & Presets", icon: "preferences-desktop-display" },
                    { title: "Diagnostics", icon: "utilities-system-monitor" }
                ]
                delegate: ItemDelegate {
                    Layout.fillWidth: true
                    text: modelData.title
                    icon.name: modelData.icon
                    icon.color: "transparent"
                    icon.width: 18; icon.height: 18
                    highlighted: root.pageIndex === index
                    onClicked: root.pageIndex = index
                }
            }

            Item { Layout.fillHeight: true }
        }

        Rectangle {
            Layout.fillHeight: true
            width: 1
            color: root.colBorderSoft
        }

        // Right content stack
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 18
            clip: true
            currentIndex: root.pageIndex

            // Page 0: General
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 14

                Label {
                    text: "General"
                    font.pixelSize: 15
                    font.bold: true
                }

                CheckBox {
                    Layout.fillWidth: true
                    text: "Live-apply effects over wired USB"
                    checked: bridge.liveApply
                    onToggled: bridge.liveApply = checked
                }

                CheckBox {
                    Layout.fillWidth: true
                    text: "Restore last session on startup"
                    checked: bridge.restoreSession
                    onToggled: bridge.restoreSession = checked
                }

                CheckBox {
                    Layout.fillWidth: true
                    text: "Enable live 30 FPS effect previews"
                    checked: bridge.livePreviewEnabled
                    onToggled: bridge.livePreviewEnabled = checked
                }

                HDivider {}

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Label {
                        text: "Battery poll interval"
                        Layout.fillWidth: true
                    }
                    SpinBox {
                        from: 5; to: 120; stepSize: 5
                        value: bridge.batteryPollSeconds
                        textFromValue: function(v) { return v + " s"; }
                        onValueModified: bridge.batteryPollSeconds = value
                    }
                }

                HDivider {}

                Label {
                    text: "System Theme Sync"
                    font.pixelSize: 14
                    font.bold: true
                }

                CheckBox {
                    Layout.fillWidth: true
                    text: "Auto-sync keyboard lighting to desktop theme"
                    checked: bridge.themeSyncEnabled
                    onToggled: bridge.themeSyncEnabled = checked
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Label {
                        text: "Sync style"
                        Layout.fillWidth: true
                    }
                    ComboBox {
                        id: themeSyncStyleCombo
                        implicitWidth: 190
                        model: [
                            { value: "solid", label: "Solid accent" },
                            { value: "two-tone", label: "Two-tone (mods + alphas)" },
                            { value: "effect", label: "Breathing effect" }
                        ]
                        textRole: "label"
                        currentIndex: {
                            for (let i = 0; i < model.length; ++i) {
                                if (model[i].value === bridge.themeSyncStyle) return i;
                            }
                            return 0;
                        }
                        onActivated: (idx) => bridge.themeSyncStyle = model[idx].value
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Label {
                        text: "Sync brightness"
                        Layout.fillWidth: true
                    }
                    SpinBox {
                        from: 1; to: 5; stepSize: 1
                        value: bridge.themeSyncBrightness
                        onValueModified: bridge.themeSyncBrightness = value
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        width: 14; height: 14; radius: 4
                        color: bridge.systemAccentHex
                        border.color: root.colBorder
                        border.width: 1
                    }

                    Label {
                        Layout.fillWidth: true
                        font.pixelSize: 12
                        color: root.colMuted
                        elide: Text.ElideRight
                        text: "Detected: " + bridge.systemAccentHex + " (" + bridge.systemPaletteSource + ")"
                    }

                    Button {
                        text: "Sync Now"
                        enabled: bridge.hasDevice && !bridge.isOfflinePreview && !root.appBusy
                        onClicked: bridge.syncWithSystemTheme()
                    }
                }

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font.pixelSize: 11
                    color: root.colMuted
                    text: "Background daemon: run `linux-keyboards watch` (or `linux-keyboards sync` from a wallpaper hook) — shares these exact settings."
                }

                Item { Layout.fillHeight: true }
            }

            // Page 1: Appearance (Themes)
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Label {
                        text: "Appearance"
                        font.pixelSize: 15
                        font.bold: true
                        Layout.fillWidth: true
                    }
                    Label {
                        text: theme.currentThemeName
                        font.pixelSize: 12
                        color: root.colMuted
                    }
                }

                ScrollView {
                    id: themeScroll
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 220
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                    GridLayout {
                        width: themeScroll.availableWidth - 6
                        columns: 2
                        columnSpacing: 10
                        rowSpacing: 10

                        Repeater {
                            model: theme.themes
                            delegate: Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 92
                                radius: Math.min(8, root.uiRadius)
                                readonly property bool selected: theme.currentThemeId === modelData.id
                                color: selected ? root.alpha(root.colAccent, 0.14) : root.colBase
                                border.width: selected ? 2 : 1
                                border.color: selected ? root.colAccent : root.colBorder

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 10

                                    Rectangle {
                                        Layout.preferredWidth: 74
                                        Layout.preferredHeight: 54
                                        radius: modelData.classicBevel ? 0 : 5
                                        color: modelData.previewStage
                                        border.width: 1
                                        border.color: root.colBorder
                                        clip: true

                                        Rectangle {
                                            anchors.left: parent.left
                                            anchors.top: parent.top
                                            anchors.bottom: parent.bottom
                                            width: 24
                                            color: modelData.previewSidebar
                                            Rectangle {
                                                anchors.left: parent.left; anchors.right: parent.right
                                                anchors.top: parent.top; anchors.margins: 4
                                                height: 4; radius: modelData.classicBevel ? 0 : 2
                                                color: modelData.previewText; opacity: 0.7
                                            }
                                            Rectangle {
                                                anchors.left: parent.left; anchors.right: parent.right
                                                anchors.bottom: parent.bottom; anchors.margins: 4
                                                height: 7; radius: modelData.classicBevel ? 0 : 2
                                                color: modelData.previewAccent
                                            }
                                        }
                                        Rectangle {
                                            anchors.right: parent.right; anchors.rightMargin: 6
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 38; height: 18
                                            radius: modelData.classicBevel ? 0 : 3
                                            color: modelData.previewWindow
                                            border.width: 1
                                            border.color: modelData.previewAccent
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        spacing: 3

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 6
                                            Label {
                                                text: modelData.name
                                                font.bold: true
                                                font.pixelSize: 13
                                                elide: Text.ElideRight
                                                Layout.fillWidth: true
                                            }
                                            Label {
                                                visible: !modelData.isBuiltIn
                                                text: "Custom"
                                                font.pixelSize: 10
                                                color: root.colAccent
                                            }
                                        }

                                        Label {
                                            text: modelData.description || modelData.author
                                            font.pixelSize: 11
                                            color: root.colMuted
                                            wrapMode: Text.WordWrap
                                            maximumLineCount: 2
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }

                                        Item { Layout.fillHeight: true }
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: theme.applyTheme(modelData.id)
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    visible: theme.restartRequired
                    Layout.fillWidth: true
                    implicitHeight: restartRow.implicitHeight + 16
                    radius: Math.min(8, root.uiRadius)
                    color: root.alpha(root.colAccent, 0.14)
                    border.width: 1
                    border.color: root.colAccent

                    RowLayout {
                        id: restartRow
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 10

                        Label {
                            Layout.fillWidth: true
                            text: "Restart Linux Keyboards to load native " + theme.currentThemeName + " controls."
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }
                        Button {
                            highlighted: true
                            icon.name: "view-refresh"
                            text: "Restart now"
                            onClicked: {
                                root.saveSessionRequested();
                                theme.restartApp();
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Button {
                        icon.name: "folder-open"
                        icon.color: "transparent"
                        text: "Themes folder"
                        onClicked: theme.openThemesFolder()
                    }
                    Button {
                        icon.name: "view-refresh"
                        text: "Reload"
                        onClicked: {
                            theme.reloadThemes();
                            root.toastRequested("Themes reloaded", false);
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: "Drop custom theme.json files in the folder"
                        font.pixelSize: 11
                        color: root.colMuted
                        elide: Text.ElideRight
                    }
                }
            }

            // Page 2: Display & Presets
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 14

                Label {
                    text: "Display & Presets"
                    font.pixelSize: 15
                    font.bold: true
                }

                CheckBox {
                    Layout.fillWidth: true
                    text: "Always use generic vector keyboard"
                    checked: bridge.forceGeneric
                    onToggled: bridge.forceGeneric = checked
                }

                HDivider {}

                Label {
                    text: "Custom presets directory"
                    font.pixelSize: 13
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    TextField {
                        id: customDirField
                        Layout.fillWidth: true
                        placeholderText: bridge.keyboardsDir()
                        text: bridge.customPresetsDir
                        onEditingFinished: bridge.customPresetsDir = text
                    }
                    Button {
                        icon.name: "folder-open"
                        icon.color: "transparent"
                        text: "Open"
                        onClicked: bridge.openPresetsFolder()
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Button {
                        icon.name: "view-refresh"
                        text: "Reload presets"
                        onClicked: {
                            bridge.customPresetsDir = customDirField.text;
                            bridge.reloadPresets();
                            root.toastRequested("Presets reloaded", false);
                        }
                    }
                    Button {
                        icon.name: "applications-graphics"
                        icon.color: "transparent"
                        text: "Open Preset Lab…"
                        onClicked: {
                            root.close();
                            root.openPresetLabRequested();
                        }
                    }
                    Item { Layout.fillWidth: true }
                }

                Item { Layout.fillHeight: true }
            }

            // Page 3: Diagnostics
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        text: "Diagnostics"
                        font.pixelSize: 15
                        font.bold: true
                        Layout.fillWidth: true
                    }
                    Label {
                        text: root.hidList.length + " interface" + (root.hidList.length === 1 ? "" : "s")
                        font.pixelSize: 12
                        color: root.colMuted
                    }
                    Button {
                        icon.name: "view-refresh"
                        text: "Rescan"
                        onClicked: root.hidList = bridge.detectedHidDevices()
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 240
                    radius: Math.min(8, root.uiRadius)
                    color: root.colBase
                    border.color: root.colBorder
                    border.width: 1
                    clip: true

                    Label {
                        visible: root.hidList.length === 0
                        anchors.centerIn: parent
                        width: parent.width - 36
                        horizontalAlignment: Text.AlignHCenter
                        text: "No vendor HID interfaces found.\nCheck USB connection and udev rules."
                        wrapMode: Text.WordWrap
                        color: root.colMuted
                    }

                    ListView {
                        id: diagView
                        anchors.fill: parent
                        anchors.margins: 1
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        visible: root.hidList.length > 0
                        model: root.hidList
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Item {
                            width: diagView.width
                            height: 56

                            ColumnLayout {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.leftMargin: 14
                                anchors.rightMargin: 18
                                spacing: 3

                                Label {
                                    text: modelData.name
                                    font.bold: true
                                    font.pixelSize: 13
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                }
                                Label {
                                    text: "USB " + modelData.vidPid + "   ·   Usage " + modelData.usage
                                    font.family: "monospace"
                                    font.pixelSize: 12
                                    color: root.colMuted
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 1
                                color: root.colBorderSoft
                                visible: index < root.hidList.length - 1
                            }
                        }
                    }
                }
            }
        }
    }
}
