import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

ApplicationWindow {
    id: win
    width: 1160
    height: 640
    minimumWidth: 920
    minimumHeight: 540
    visible: true
    title: bridge.hasDevice ? (bridge.deviceName + " · Linux Keyboards") : "Linux Keyboards"
    color: palette.window

    // ------------------------------------------------------------------ state
    property var swatches: ["#ff3b30", "#ff9500", "#ffcc00", "#34c759", "#00c7be", "#30b0c7",
                            "#0a84ff", "#5e5ce6", "#bf5af2", "#ff2d92", "#ffffff", "#000000"]
    property string brush: "#ff3b30"
    property string effectColor: "#0a84ff"
    property bool busy: false
    property string transport: "none"      // wired | dongle | none
    property int battery: -1
    property string toastText: ""
    property bool toastError: false
    property int brightness: 5
    property int effectId: 6
    property int speed: 3
    property int direction: 0
    property bool colorful: false
    property bool eyedropperMode: false
    property bool initialProbeDone: false
    property bool restoringState: false

    // Dynamic tabs derived from active device capabilities
    property var availableTabs: {
        var t = [];
        if (bridge.hasPerKeyRgb) t.push({ key: "perkey", title: "Per-key" });
        if (bridge.hasEffects) t.push({ key: "effects", title: "Effects" });
        if (bridge.hasKeymap) t.push({ key: "keymap", title: "Keymap" });
        return t;
    }
    property int tab: 0
    readonly property string activeMode: (tab >= 0 && tab < availableTabs.length) ? availableTabs[tab].key : ""

    // VIA keymap state
    property int currentLayer: 0
    property int selectedKeyIndex: -1
    property var keymapLabels: []
    property string keycodeFilter: ""

    // ---- native system palette (adapts to Darkly / Breeze / Fusion, light or dark)
    readonly property color colWindow: palette.window
    readonly property color colText: palette.windowText
    readonly property color colBase: palette.base
    readonly property color colDark: palette.dark
    readonly property color colAccent: palette.highlight
    readonly property color colOnAccent: lumC(colAccent) > 0.55 ? "#111114" : "#ffffff"
    readonly property color colBorder: alpha(colText, 0.14)
    readonly property color colBorderSoft: alpha(colText, 0.08)
    readonly property color colMuted: alpha(colText, 0.56)
    readonly property color colSidebar: mix(colWindow, colBase, 0.58)
    readonly property color colStageTop: mix(colWindow, colDark, 0.12)
    readonly property color colStageBot: mix(colWindow, colDark, 0.28)

    function alpha(c, a) { return Qt.rgba(c.r, c.g, c.b, a); }
    function lumC(c) { return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b; }
    function mix(a, b, t) { return Qt.rgba(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, 1); }

    // Active effect metadata from effectsModel
    property var currentEffectObj: ({ isOff: false, alwaysRainbow: false, usesSpeed: true, usesDirection: false, isReactive: false, hasPreview: true })
    readonly property bool fxIsOff: !!currentEffectObj.isOff
    readonly property bool fxAlwaysRainbow: !!currentEffectObj.alwaysRainbow
    readonly property bool fxIsRainbow: fxAlwaysRainbow || win.colorful
    readonly property bool fxUsesColor: !fxIsOff && !fxAlwaysRainbow
    readonly property bool fxUsesSpeed: !!currentEffectObj.usesSpeed
    readonly property bool fxUsesDirection: !!currentEffectObj.usesDirection
    readonly property bool fxIsReactive: !!currentEffectObj.isReactive
    readonly property bool fxHasPreview: currentEffectObj.hasPreview !== false

    // ------------------------------------------------------------------ helpers
    function hexOf(c) {
        function h(v) { var s = Math.round(Math.max(0, Math.min(1, v)) * 255).toString(16); return s.length < 2 ? "0" + s : s; }
        return "#" + h(c.r) + h(c.g) + h(c.b);
    }
    function showToast(msg, isErr) {
        win.toastText = msg;
        win.toastError = !!isErr;
        toastTimer.restart();
    }
    function currentUiState() {
        return {
            mode: win.activeMode,
            brush: win.brush,
            effectColor: win.effectColor,
            brightness: win.brightness,
            effectId: win.effectId,
            speed: win.speed,
            direction: win.direction,
            colorful: win.colorful
        };
    }
    function applyUiState(st) {
        if (!st) return;
        win.restoringState = true;
        if (st.brush !== undefined) win.brush = st.brush;
        if (st.effectColor !== undefined) win.effectColor = st.effectColor;
        if (st.brightness !== undefined) win.brightness = st.brightness;
        if (st.effectId !== undefined) win.effectId = st.effectId;
        if (st.speed !== undefined) win.speed = st.speed;
        if (st.direction !== undefined) win.direction = st.direction;
        if (st.colorful !== undefined) win.colorful = !!st.colorful;
        if (st.mode !== undefined) {
            for (var i = 0; i < win.availableTabs.length; i++) {
                if (win.availableTabs[i].key === st.mode) {
                    win.tab = i;
                    break;
                }
            }
        }
        win.restoringState = false;
        syncCurrentEffectObj();
        syncEffectPreview();
    }
    function scheduleSessionSave() {
        if (!win.restoringState && bridge.hasDevice && bridge.restoreSession) {
            sessionSaveTimer.restart();
        }
    }
    function scheduleLiveApply() {
        if (!win.restoringState && bridge.hasDevice && !bridge.isOfflinePreview
                && win.activeMode === "effects" && win.transport === "wired" && bridge.liveApply) {
            liveApplyTimer.restart();
        }
    }

    property var keyLayout: []
    property var keyColors: startupColors
    property var keySlots: []
    property var keyLabels: []
    property var keyRects: []
    property var allKeycodes: []
    property int hoveredKey: -1

    function paint(i) { if (i >= 0 && keyColors[i] !== brush) bridge.setColor(i, brush); }
    function erase(i) { if (i >= 0 && keyColors[i] !== "#000000") bridge.setColor(i, "#000000"); }
    function eyedrop(i) {
        if (i >= 0 && i < keyColors.length && keyColors[i]) {
            win.brush = keyColors[i];
            win.eyedropperMode = false;
            showToast("Picked " + keyColors[i], false);
        }
    }
    function syncEffectPreview() {
        bridge.setEffectPreview(win.effectId, win.effectColor, win.speed, win.direction, win.colorful);
    }
    function syncCurrentEffectObj() {
        for (var i = 0; i < effectsModel.count; i++) {
            var e = effectsModel.get(i);
            if (e.id === win.effectId) {
                win.currentEffectObj = {
                    isOff: e.isOff, alwaysRainbow: e.alwaysRainbow,
                    usesSpeed: e.usesSpeed, usesDirection: e.usesDirection,
                    isReactive: e.isReactive, hasPreview: e.hasPreview
                };
                if (effectBox.currentIndex !== i) effectBox.currentIndex = i;
                return;
            }
        }
    }
    function reloadDeviceData() {
        var L = bridge.layout();
        var sl = [], lb = [];
        for (var i = 0; i < L.length; i++) {
            sl.push(L[i].slot);
            lb.push(L[i].label);
        }
        win.keyLayout = L;
        win.keySlots = sl;
        win.keyLabels = lb;
        win.keyRects = bridge.keyRects();

        effectsModel.clear();
        var E = bridge.effects();
        var found = false;
        for (var j = 0; j < E.length; j++) {
            effectsModel.append(E[j]);
            if (E[j].id === win.effectId) found = true;
        }
        if (!found && E.length > 0) win.effectId = E[0].id;
        syncCurrentEffectObj();

        if (win.tab >= win.availableTabs.length) win.tab = 0;
        win.selectedKeyIndex = -1;

        if (bridge.hasDevice && bridge.restoreSession) {
            var sess = bridge.loadSessionState();
            if (sess && Object.keys(sess).length > 0) applyUiState(sess);
        }

        if (bridge.hasKeymap && !bridge.isOfflinePreview) bridge.readKeymapLayer(win.currentLayer);
        bridge.previewActive = bridge.hasDevice && (win.activeMode === "effects");
        syncEffectPreview();
    }

    onTabChanged: {
        if (modeTabs.count > 0 && win.tab >= 0 && win.tab < modeTabs.count && modeTabs.currentIndex !== win.tab) {
            modeTabs.currentIndex = win.tab;
        }
    }
    onActiveModeChanged: {
        win.eyedropperMode = false;
        bridge.previewActive = bridge.hasDevice && (win.activeMode === "effects");
        if (win.activeMode === "effects") syncEffectPreview();
        if (win.activeMode === "keymap" && bridge.hasKeymap && !bridge.isOfflinePreview) bridge.readKeymapLayer(win.currentLayer);
        scheduleSessionSave();
    }
    onEffectIdChanged: { syncCurrentEffectObj(); syncEffectPreview(); scheduleSessionSave(); scheduleLiveApply(); }
    onEffectColorChanged: { syncEffectPreview(); scheduleSessionSave(); scheduleLiveApply(); }
    onSpeedChanged: { syncEffectPreview(); scheduleSessionSave(); scheduleLiveApply(); }
    onDirectionChanged: { syncEffectPreview(); scheduleSessionSave(); scheduleLiveApply(); }
    onColorfulChanged: { syncEffectPreview(); scheduleSessionSave(); scheduleLiveApply(); }
    onBrightnessChanged: { scheduleSessionSave(); scheduleLiveApply(); }
    onBrushChanged: scheduleSessionSave()
    onClosing: {
        if (bridge.hasDevice && bridge.restoreSession) {
            bridge.saveSessionState(win.currentUiState());
        }
    }

    // Global keyboard shortcuts
    Shortcut { sequences: [StandardKey.Undo]; enabled: bridge.hasDevice && win.activeMode === "perkey" && bridge.canUndo; onActivated: bridge.undo() }
    Shortcut { sequences: [StandardKey.Redo, "Ctrl+Y"]; enabled: bridge.hasDevice && win.activeMode === "perkey" && bridge.canRedo; onActivated: bridge.redo() }
    Shortcut { sequence: "Ctrl+,"; onActivated: settingsDialog.open() }
    Shortcut { sequence: "Ctrl+L"; onActivated: presetLabDialog.openLab() }

    ListModel { id: effectsModel }

    Timer { id: toastTimer; interval: 2800; onTriggered: win.toastText = "" }
    Timer { id: sessionSaveTimer; interval: 450; onTriggered: bridge.saveSessionState(win.currentUiState()) }
    Timer {
        id: liveApplyTimer
        interval: 120
        onTriggered: {
            if (bridge.hasDevice && !bridge.isOfflinePreview && win.activeMode === "effects"
                    && win.transport === "wired" && bridge.liveApply && !win.busy) {
                bridge.applyEffect(win.effectId, win.effectColor, win.brightness, win.speed, win.direction, win.colorful);
            }
        }
    }
    NumberAnimation { id: mixAnim; target: artKb; property: "mixT"; from: 0; to: 1; duration: 200; easing.type: Easing.OutCubic }

    Connections {
        target: bridge
        function onDeviceChanged() { win.reloadDeviceData(); }
        function onColorsReset(list) { win.keyColors = list; win.scheduleSessionSave(); }
        function onColorChanged(index, hex) {
            var c = win.keyColors.slice();
            c[index] = hex;
            win.keyColors = c;
            win.scheduleSessionSave();
        }
        function onLutChanged() { if (!artKb.previewMode) mixAnim.restart(); }
        function onBusyChanged(b) { win.busy = b; }
        function onTransportChanged(kind, bat) {
            win.transport = kind;
            win.battery = bat;
        }
        function onKeymapLayerLoaded(layer, labels) {
            if (layer === win.currentLayer) win.keymapLabels = labels;
        }
        function onJobDone(op, ok, msg) {
            if (op === "probe") win.initialProbeDone = true;
            if (op !== "probe" || (!ok && bridge.hasDevice)) showToast(msg, !ok);
        }
    }

    Component.onCompleted: {
        win.allKeycodes = bridge.commonKeycodes();
        bridge.refresh();
    }

    // ------------------------------------------------------------------ Empty state (no keyboard connected)
    Rectangle {
        anchors.fill: parent
        visible: !bridge.hasDevice
        gradient: Gradient {
            GradientStop { position: 0.0; color: win.colStageTop }
            GradientStop { position: 1.0; color: win.colStageBot }
        }

        // Top-right settings button in empty state
        ToolButton {
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: 16
            icon.name: "configure"
            text: "Settings"
            display: AbstractButton.TextBesideIcon
            onClicked: settingsDialog.open()
        }

        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(parent.width - 80, 440)
            spacing: 14

            // Keyboard emblem
            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                width: 68; height: 68; radius: 18
                color: win.alpha(win.colText, 0.06)
                border.color: win.colBorderSoft
                border.width: 1

                ToolButton {
                    anchors.centerIn: parent
                    enabled: false
                    icon.name: "input-keyboard"
                    icon.width: 34; icon.height: 34
                    opacity: 0.85
                }
            }

            Label {
                Layout.alignment: Qt.AlignHCenter
                text: win.initialProbeDone ? "No keyboard detected" : "Scanning for keyboards…"
                font.pixelSize: 20
                font.bold: true
            }

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: win.colMuted
                font.pixelSize: 13
                text: "Connect a Galaxy 70 or QMK/VIA keyboard. If it's already plugged in, check udev permissions."
            }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 8
                spacing: 10

                Button {
                    highlighted: true
                    enabled: !win.busy
                    icon.name: "view-refresh"
                    text: win.busy ? "Scanning…" : "Scan again"
                    onClicked: bridge.refresh()
                }

                Button {
                    icon.name: "applications-graphics"
                    text: "Presets & Lab"
                    onClicked: presetLabDialog.openLab()
                }
            }
        }
    }

    // ------------------------------------------------------------------ 2-column studio layout
    RowLayout {
        anchors.fill: parent
        visible: bridge.hasDevice
        spacing: 0

        // ============================================================ left control sidebar
        Rectangle {
            Layout.preferredWidth: 332
            Layout.minimumWidth: 332
            Layout.maximumWidth: 332
            Layout.fillHeight: true
            color: win.colSidebar

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                // ---- device identity + connection status + utility actions
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.margins: 18
                    Layout.bottomMargin: 14
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Label {
                            text: bridge.deviceName
                            font.pixelSize: 17
                            font.bold: true
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        ToolButton {
                            icon.name: "applications-graphics"
                            implicitWidth: 28; implicitHeight: 28
                            ToolTip.visible: hovered
                            ToolTip.text: "Preset Lab (Ctrl+L)"
                            onClicked: presetLabDialog.openLab()
                        }

                        ToolButton {
                            icon.name: "documentinfo"
                            implicitWidth: 28; implicitHeight: 28
                            ToolTip.visible: hovered
                            ToolTip.text: "Keyboard specs & info"
                            onClicked: specsDialog.openSpecs()
                        }

                        ToolButton {
                            icon.name: "configure"
                            implicitWidth: 28; implicitHeight: 28
                            ToolTip.visible: hovered
                            ToolTip.text: "Settings (Ctrl+,)"
                            onClicked: settingsDialog.open()
                        }
                    }

                    // Status strip
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 7

                        Rectangle {
                            width: 8; height: 8; radius: 4
                            color: win.busy ? "#ffcc00"
                                 : win.transport === "wired" ? "#34c759"
                                 : win.transport === "dongle" ? "#0a84ff"
                                 : bridge.isOfflinePreview ? "#bf5af2" : "#ff453a"
                        }
                        Label {
                            Layout.fillWidth: true
                            text: win.busy ? "Working…"
                                : win.transport === "wired" ? "USB wired"
                                : win.transport === "dongle" ? ("2.4 GHz" + (win.battery >= 0 ? " · " + win.battery + "%" : ""))
                                : bridge.isOfflinePreview ? "Offline preview"
                                : "Disconnected"
                            color: win.colMuted
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                        ToolButton {
                            visible: bridge.hasBattery && !bridge.isOfflinePreview
                            icon.name: "view-refresh"
                            implicitWidth: 24; implicitHeight: 24
                            padding: 0
                            ToolTip.visible: hovered
                            ToolTip.text: "Refresh battery"
                            onClicked: bridge.readBattery()
                        }
                        ToolButton {
                            visible: bridge.isOfflinePreview
                            icon.name: "view-refresh"
                            implicitWidth: 24; implicitHeight: 24
                            padding: 0
                            ToolTip.visible: hovered
                            ToolTip.text: "Scan for hardware"
                            onClicked: bridge.refresh()
                        }
                        ToolButton {
                            visible: bridge.isOfflinePreview
                            icon.name: "window-close"
                            implicitWidth: 24; implicitHeight: 24
                            padding: 0
                            ToolTip.visible: hovered
                            ToolTip.text: "Close offline preview"
                            onClicked: bridge.closeOfflineDevice()
                        }
                    }

                    // Dynamic native Darkly mode switcher
                    TabBar {
                        id: modeTabs
                        Layout.fillWidth: true
                        implicitWidth: 0
                        visible: win.availableTabs.length > 1
                        onCurrentIndexChanged: {
                            if (currentIndex >= 0 && currentIndex < win.availableTabs.length && win.tab !== currentIndex) {
                                win.tab = currentIndex;
                            }
                        }
                        onCountChanged: {
                            if (count > 0) {
                                var target = Math.max(0, Math.min(win.tab, count - 1));
                                if (currentIndex !== target) currentIndex = target;
                                if (win.tab !== target) win.tab = target;
                            }
                        }
                        Repeater {
                            model: win.availableTabs
                            delegate: TabButton {
                                text: modelData.title
                                width: modeTabs.width / Math.max(1, win.availableTabs.length)
                            }
                        }
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: win.colBorderSoft }

                // ---- mode-specific controls
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.margins: 18

                    // ---- Mode: Per-key
                    ColumnLayout {
                        anchors.fill: parent
                        visible: win.activeMode === "perkey"
                        spacing: 12

                        // Named profiles row
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            ComboBox {
                                id: profileBox
                                Layout.fillWidth: true
                                model: bridge.profileNames.length > 0 ? bridge.profileNames : ["No saved profiles"]
                                enabled: bridge.profileNames.length > 0
                                currentIndex: {
                                    var idx = bridge.profileNames.indexOf(bridge.activeProfile);
                                    return idx >= 0 ? idx : 0;
                                }
                                onActivated: (idx) => {
                                    if (idx >= 0 && idx < bridge.profileNames.length) {
                                        var name = bridge.profileNames[idx];
                                        var st = bridge.loadProfile(name);
                                        win.applyUiState(st);
                                        showToast("Loaded profile \"" + name + "\"", false);
                                    }
                                }
                            }
                            ToolButton {
                                icon.name: "document-save"
                                implicitWidth: 30; implicitHeight: 30
                                enabled: bridge.activeProfile.length > 0
                                ToolTip.visible: hovered
                                ToolTip.text: "Update \"" + bridge.activeProfile + "\""
                                onClicked: {
                                    bridge.saveProfile(bridge.activeProfile, win.currentUiState());
                                    showToast("Saved profile \"" + bridge.activeProfile + "\"", false);
                                }
                            }
                            ToolButton {
                                icon.name: "list-add"
                                implicitWidth: 30; implicitHeight: 30
                                ToolTip.visible: hovered
                                ToolTip.text: "Save as new profile…"
                                onClicked: {
                                    profileNameInput.text = "";
                                    saveProfileDialog.open();
                                }
                            }
                            ToolButton {
                                icon.name: "edit-delete"
                                implicitWidth: 30; implicitHeight: 30
                                enabled: bridge.activeProfile.length > 0
                                ToolTip.visible: hovered
                                ToolTip.text: "Delete profile"
                                onClicked: {
                                    var delName = bridge.activeProfile;
                                    bridge.deleteProfile(delName);
                                    showToast("Deleted profile \"" + delName + "\"", false);
                                }
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 6
                            columnSpacing: 10
                            rowSpacing: 10
                            Repeater {
                                model: win.swatches
                                delegate: Item {
                                    Layout.fillWidth: true
                                    implicitHeight: 32
                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 30; height: 30; radius: 15
                                        color: modelData
                                        readonly property bool selected: win.brush.toLowerCase() === modelData.toLowerCase()
                                        border.width: selected ? 3 : 1
                                        border.color: selected ? win.colAccent : win.colBorder
                                        Behavior on border.width { NumberAnimation { duration: 100 } }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: { win.eyedropperMode = false; win.brush = modelData; }
                                        }
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Rectangle {
                                width: 28; height: 28; radius: 6
                                color: win.brush
                                border.color: win.colBorder; border.width: 1
                            }
                            TextField {
                                id: hexField
                                Layout.fillWidth: true
                                text: win.brush
                                font.family: "monospace"
                                selectByMouse: true
                                validator: RegularExpressionValidator { regularExpression: /^#?[0-9a-fA-F]{6}$/ }
                                onEditingFinished: if (acceptableInput) win.brush = (text.charAt(0) === "#" ? text : "#" + text).toLowerCase()
                            }
                            ToolButton {
                                icon.name: "color-picker"
                                checkable: true
                                checked: win.eyedropperMode
                                implicitWidth: 30; implicitHeight: 30
                                ToolTip.visible: hovered
                                ToolTip.text: "Eyedropper (or Alt+Click any key)"
                                onClicked: win.eyedropperMode = checked
                            }
                            Button {
                                text: "Pick…"
                                onClicked: { picker.selectedColor = win.brush; picker.open() }
                            }
                        }

                        // Painting tools: Undo, Redo, Desktop Accent
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            ToolButton {
                                icon.name: "edit-undo"
                                enabled: bridge.canUndo
                                ToolTip.visible: hovered
                                ToolTip.text: "Undo (Ctrl+Z)"
                                onClicked: bridge.undo()
                            }
                            ToolButton {
                                icon.name: "edit-redo"
                                enabled: bridge.canRedo
                                ToolTip.visible: hovered
                                ToolTip.text: "Redo (Ctrl+Y)"
                                onClicked: bridge.redo()
                            }
                            Item { Layout.fillWidth: true }
                            Button {
                                icon.name: "color-management"
                                text: "Theme accent"
                                ToolTip.visible: hovered
                                ToolTip.text: "Set brush to active desktop accent (" + win.hexOf(win.colAccent) + ")"
                                onClicked: {
                                    win.eyedropperMode = false;
                                    win.brush = win.hexOf(win.colAccent);
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Button {
                                Layout.fillWidth: true
                                icon.name: "format-fill-color"
                                text: "Fill all"
                                onClicked: bridge.fillAll(win.brush)
                            }
                            Button {
                                Layout.fillWidth: true
                                icon.name: "edit-clear"
                                text: "Clear"
                                onClicked: bridge.fillAll("#000000")
                            }
                        }

                        Item { Layout.fillHeight: true }
                    }

                    // ---- Mode: Effects
                    ColumnLayout {
                        anchors.fill: parent
                        visible: win.activeMode === "effects"
                        spacing: 14

                        ComboBox {
                            id: effectBox
                            Layout.fillWidth: true
                            textRole: "name"
                            model: effectsModel
                            onActivated: (idx) => { win.effectId = effectsModel.get(idx).id; }
                        }

                        // Colour selection: Rainbow swatch + solid swatches + custom picker
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            enabled: !win.fxIsOff
                            opacity: enabled ? 1.0 : 0.40
                            Behavior on opacity { NumberAnimation { duration: 140 } }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Rectangle {
                                    width: 28; height: 28; radius: 6
                                    color: win.fxIsRainbow ? "transparent" : win.effectColor
                                    border.color: win.colBorder; border.width: 1
                                    gradient: win.fxIsRainbow ? rainbowGrad : null
                                    Gradient {
                                        id: rainbowGrad
                                        orientation: Gradient.Horizontal
                                        GradientStop { position: 0.0; color: "#ff3b30" }
                                        GradientStop { position: 0.25; color: "#ffcc00" }
                                        GradientStop { position: 0.5; color: "#34c759" }
                                        GradientStop { position: 0.75; color: "#0a84ff" }
                                        GradientStop { position: 1.0; color: "#bf5af2" }
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        enabled: win.fxUsesColor
                                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: { effectPicker.selectedColor = win.effectColor; effectPicker.open() }
                                    }
                                }
                                Label { text: "Colour"; Layout.fillWidth: true }
                                Label {
                                    text: win.fxIsRainbow ? "Rainbow" : win.effectColor
                                    color: win.colMuted
                                    font.family: win.fxIsRainbow ? "" : "monospace"
                                    font.pixelSize: 12
                                }
                                Button {
                                    text: "Pick…"
                                    enabled: win.fxUsesColor
                                    onClicked: { effectPicker.selectedColor = win.effectColor; effectPicker.open() }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Rectangle {
                                    width: 26; height: 26; radius: 13
                                    gradient: Gradient {
                                        orientation: Gradient.Horizontal
                                        GradientStop { position: 0.0; color: "#ff3b30" }
                                        GradientStop { position: 0.33; color: "#ffcc00" }
                                        GradientStop { position: 0.66; color: "#34c759" }
                                        GradientStop { position: 1.0; color: "#0a84ff" }
                                    }
                                    border.width: win.fxIsRainbow ? 3 : 1
                                    border.color: win.fxIsRainbow ? win.colAccent : win.colBorder
                                    Behavior on border.width { NumberAnimation { duration: 100 } }
                                    ToolTip.visible: rbMa.containsMouse
                                    ToolTip.text: "Multicolour"
                                    MouseArea {
                                        id: rbMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: win.colorful = true
                                    }
                                }

                                Repeater {
                                    model: ["#ff3b30", "#ff9500", "#ffcc00", "#34c759", "#0a84ff", "#bf5af2", "#ffffff"]
                                    delegate: Rectangle {
                                        width: 26; height: 26; radius: 13
                                        color: modelData
                                        enabled: win.fxUsesColor
                                        opacity: enabled ? 1.0 : 0.35
                                        readonly property bool selected: !win.fxIsRainbow && win.effectColor.toLowerCase() === modelData.toLowerCase()
                                        border.width: selected ? 3 : 1
                                        border.color: selected ? win.colAccent : win.colBorder
                                        Behavior on border.width { NumberAnimation { duration: 100 } }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                win.colorful = false;
                                                win.effectColor = modelData;
                                            }
                                        }
                                    }
                                }
                                Item { Layout.fillWidth: true }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            enabled: win.fxUsesSpeed
                            opacity: enabled ? 1.0 : 0.40
                            Label { text: "Speed"; Layout.preferredWidth: 68 }
                            Slider {
                                Layout.fillWidth: true
                                from: 0; to: 5; stepSize: 1; snapMode: Slider.SnapAlways
                                value: win.speed
                                onMoved: win.speed = Math.round(value)
                            }
                            Label { text: win.speed; font.bold: true; Layout.preferredWidth: 16; horizontalAlignment: Text.AlignRight }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            enabled: win.fxUsesDirection
                            opacity: enabled ? 1.0 : 0.40
                            Label { text: "Direction"; Layout.preferredWidth: 68 }
                            ComboBox {
                                Layout.fillWidth: true
                                model: ["Left", "Right", "Up", "Down"]
                                currentIndex: win.direction
                                onActivated: (idx) => win.direction = idx
                            }
                        }

                        CheckBox {
                            visible: win.transport === "wired" && !bridge.isOfflinePreview
                            Layout.fillWidth: true
                            text: "Live-apply over USB"
                            checked: bridge.liveApply
                            onToggled: {
                                bridge.liveApply = checked;
                                if (checked) win.scheduleLiveApply();
                            }
                        }

                        Label {
                            visible: !win.fxHasPreview || !bridge.livePreviewEnabled
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            color: win.colMuted
                            font.pixelSize: 12
                            text: (win.transport === "wired" && !bridge.isOfflinePreview && bridge.liveApply)
                                ? "Changes apply live on your keyboard."
                                : "Static colour preview — firmware effect runs on keyboard."
                        }

                        Item { Layout.fillHeight: true }
                    }

                    // ---- Mode: Keymap (VIA)
                    ColumnLayout {
                        anchors.fill: parent
                        visible: win.activeMode === "keymap"
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Label { text: "Layer"; Layout.preferredWidth: 52 }
                            ComboBox {
                                Layout.fillWidth: true
                                model: {
                                    var a = [];
                                    for (var i = 0; i < Math.max(1, bridge.layerCount); i++) a.push("Layer " + i);
                                    return a;
                                }
                                currentIndex: win.currentLayer
                                onActivated: (idx) => {
                                    win.currentLayer = idx;
                                    bridge.readKeymapLayer(idx);
                                }
                            }
                        }

                        TextField {
                            Layout.fillWidth: true
                            placeholderText: "Filter keycodes…"
                            text: win.keycodeFilter
                            onTextChanged: win.keycodeFilter = text.toLowerCase()
                        }

                        ScrollView {
                            id: keymapScroll
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                            Flow {
                                width: keymapScroll.availableWidth
                                spacing: 6
                                Repeater {
                                    model: win.allKeycodes
                                    delegate: Button {
                                        visible: win.keycodeFilter.length === 0 || modelData.label.toLowerCase().indexOf(win.keycodeFilter) >= 0
                                        text: modelData.label
                                        enabled: win.selectedKeyIndex >= 0 && !win.busy && !bridge.isOfflinePreview
                                        implicitHeight: 30
                                        onClicked: bridge.setKeycode(win.currentLayer, win.selectedKeyIndex, modelData.code)
                                    }
                                }
                            }
                        }
                    }
                }

                // ---- pinned bottom bar (lighting modes only)
                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: win.colBorderSoft
                    visible: win.activeMode !== "keymap"
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.margins: 18
                    Layout.topMargin: 12
                    spacing: 10
                    visible: win.activeMode !== "keymap"

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        enabled: !(win.activeMode === "effects" && win.fxIsOff)
                        opacity: enabled ? 1.0 : 0.40
                        Label { text: "Brightness"; Layout.preferredWidth: 68 }
                        Slider {
                            Layout.fillWidth: true
                            from: 0; to: 5; stepSize: 1; snapMode: Slider.SnapAlways
                            value: win.brightness
                            onMoved: win.brightness = Math.round(value)
                        }
                        Label {
                            text: win.brightness
                            font.bold: true
                            Layout.preferredWidth: 16
                            horizontalAlignment: Text.AlignRight
                        }
                    }

                    Button {
                        Layout.fillWidth: true
                        implicitHeight: 38
                        highlighted: true
                        icon.name: "dialog-ok-apply"
                        enabled: !win.busy && !bridge.isOfflinePreview && !(win.activeMode === "effects" && win.transport === "dongle")
                        text: bridge.isOfflinePreview ? "Offline preview"
                            : (win.activeMode === "effects" && win.transport === "dongle") ? "USB cable required"
                            : "Apply"
                        onClicked: {
                            if (win.activeMode === "perkey") bridge.applyPerKey(win.brightness);
                            else bridge.applyEffect(win.effectId, win.effectColor, win.brightness, win.speed, win.direction, win.colorful);
                        }
                    }

                    Button {
                        Layout.fillWidth: true
                        visible: win.activeMode === "perkey" && bridge.hasReadBack
                        icon.name: "download"
                        text: "Read from keyboard"
                        enabled: !win.busy && !bridge.isOfflinePreview && win.transport !== "dongle"
                        ToolTip.visible: hovered && !enabled
                        ToolTip.text: "Requires USB cable"
                        onClicked: bridge.readKeys()
                    }
                }
            }
        }

        // Crisp 1px vertical separator
        Rectangle {
            Layout.fillHeight: true
            width: 1
            color: win.colBorderSoft
        }

        // ============================================================ hero keyboard stage
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            gradient: Gradient {
                GradientStop { position: 0.0; color: win.colStageTop }
                GradientStop { position: 1.0; color: win.colStageBot }
            }

            // High-fidelity art-pack renderer (when an art pack is installed)
            ArtKeyboard {
                id: artKb
                visible: bridge.hasArtPack
                anchors.fill: parent
                anchors.leftMargin: 36
                anchors.rightMargin: 36
                anchors.topMargin: 32
                anchors.bottomMargin: 48
                baseSource: bridge.artBaseUrl
                slotSource: bridge.artSlotUrl
                glowSource: bridge.artGlowUrl
                normalSource: bridge.artNormalUrl
                artW: bridge.artWidth
                artH: bridge.artHeight
                artVersion: bridge.artVersion
                rects: win.keyRects
                slots: win.keySlots
                brightness: win.brightness
                previewMode: win.activeMode === "effects"
                keymapMode: win.activeMode === "keymap"
                eyedropperMode: win.eyedropperMode
                mixT: 1.0
                lutSource: "image://galaxy70/lut?v=" + bridge.lutVersion
                lutPrevSource: "image://galaxy70/lutprev?v=" + bridge.lutPrevVersion
                previewLutSource: "image://galaxy70/preview?v=" + bridge.previewLutVersion
                lightmapSource: "image://galaxy70/lightmap?v=" + bridge.lutVersion
                lightmapPrevSource: "image://galaxy70/lightmapprev?v=" + bridge.lutPrevVersion
                previewLightmapSource: "image://galaxy70/previewlightmap?v=" + bridge.previewLutVersion
                onStrokeStarted: bridge.beginStroke()
                onPaintRequested: (index) => win.paint(index)
                onEraseRequested: (index) => win.erase(index)
                onEyedropRequested: (index) => win.eyedrop(index)
                onKeyTriggered: (index) => bridge.triggerPreviewKey(index)
                onKeySelected: (index) => win.selectedKeyIndex = index
                onHoverIndexChanged: if (visible) win.hoveredKey = hoverIndex
            }

            // Generic geometry-based fallback renderer (for any board without an art pack)
            GenericKeyboard {
                id: genericKb
                visible: !bridge.hasArtPack
                anchors.fill: parent
                anchors.leftMargin: 36
                anchors.rightMargin: 36
                anchors.topMargin: 32
                anchors.bottomMargin: 48
                layout: win.keyLayout
                colors: win.activeMode === "effects" ? bridge.previewColors : win.keyColors
                keymapLabels: win.keymapLabels
                selectedIndex: win.selectedKeyIndex
                brightness: win.brightness
                previewMode: win.activeMode === "effects"
                keymapMode: win.activeMode === "keymap"
                eyedropperMode: win.eyedropperMode
                onStrokeStarted: bridge.beginStroke()
                onPaintRequested: (index) => win.paint(index)
                onEraseRequested: (index) => win.erase(index)
                onEyedropRequested: (index) => win.eyedrop(index)
                onKeyTriggered: (index) => bridge.triggerPreviewKey(index)
                onKeySelected: (index) => win.selectedKeyIndex = index
                onHoverIndexChanged: if (visible) win.hoveredKey = hoverIndex
            }

            // Clear stage indicator badge for offline preview / live-on-keyboard / static preview
            Rectangle {
                readonly property string badgeText:
                    bridge.isOfflinePreview ? "Offline preview"
                  : (win.activeMode === "effects" && win.transport === "wired" && bridge.liveApply) ? "Live on keyboard"
                  : (win.activeMode === "effects" && !win.fxHasPreview) ? "Static preview"
                  : ""
                visible: badgeText.length > 0
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 16
                radius: 12
                implicitWidth: badgeRow.implicitWidth + 18
                implicitHeight: 24
                color: win.alpha(win.colWindow, 0.72)
                border.color: win.colBorderSoft
                border.width: 1

                RowLayout {
                    id: badgeRow
                    anchors.centerIn: parent
                    spacing: 6
                    Rectangle {
                        width: 7; height: 7; radius: 4
                        color: bridge.isOfflinePreview ? "#bf5af2"
                             : (win.transport === "wired" && bridge.liveApply) ? "#34c759"
                             : win.colMuted
                    }
                    Label {
                        text: parent.parent.badgeText
                        font.pixelSize: 11
                        color: win.colText
                    }
                }
            }

            // Quiet hover readout / transient toast below the keyboard
            RowLayout {
                id: stageReadout
                readonly property bool showToastNow: win.toastText.length > 0
                readonly property bool showEyedropNow: !showToastNow && win.activeMode === "perkey" && win.eyedropperMode
                readonly property bool showHoverNow: !showToastNow && !showEyedropNow && win.activeMode === "perkey" && win.hoveredKey >= 0
                readonly property bool showReactiveNow: !showToastNow && win.activeMode === "effects" && win.fxIsReactive
                readonly property bool showKeymapNow: !showToastNow && win.activeMode === "keymap" && win.selectedKeyIndex >= 0
                readonly property bool active: showToastNow || showEyedropNow || showHoverNow || showReactiveNow || showKeymapNow

                property string cachedText: ""
                property color cachedSwatch: "transparent"
                property bool cachedHasSwatch: false
                property bool cachedIsToast: false
                property bool cachedIsError: false

                function updateCache() {
                    if (win.toastText.length > 0) {
                        cachedText = win.toastText;
                        cachedHasSwatch = false;
                        cachedIsToast = true;
                        cachedIsError = win.toastError;
                    } else if (win.activeMode === "perkey" && win.eyedropperMode) {
                        cachedText = win.hoveredKey >= 0
                            ? ("Pick " + (win.keyLabels[win.hoveredKey] || "") + " (" + (win.keyColors[win.hoveredKey] || "") + ")")
                            : "Click any key to pick its colour";
                        cachedSwatch = win.hoveredKey >= 0 ? (win.keyColors[win.hoveredKey] || "transparent") : "transparent";
                        cachedHasSwatch = win.hoveredKey >= 0;
                        cachedIsToast = false;
                        cachedIsError = false;
                    } else if (win.activeMode === "perkey" && win.hoveredKey >= 0) {
                        cachedText = (win.keyLabels[win.hoveredKey] || "") + "  " + (win.keyColors[win.hoveredKey] || "");
                        cachedSwatch = win.keyColors[win.hoveredKey] || "transparent";
                        cachedHasSwatch = true;
                        cachedIsToast = false;
                        cachedIsError = false;
                    } else if (win.activeMode === "effects" && win.fxIsReactive) {
                        cachedText = "Click any key to trigger";
                        cachedHasSwatch = false;
                        cachedIsToast = false;
                        cachedIsError = false;
                    } else if (win.activeMode === "keymap" && win.selectedKeyIndex >= 0) {
                        var kl = (win.selectedKeyIndex < win.keymapLabels.length && win.keymapLabels[win.selectedKeyIndex])
                               ? win.keymapLabels[win.selectedKeyIndex] : (win.keyLabels[win.selectedKeyIndex] || "");
                        cachedText = "Selected: " + kl;
                        cachedHasSwatch = false;
                        cachedIsToast = false;
                        cachedIsError = false;
                    }
                }

                onShowToastNowChanged: updateCache()
                onShowEyedropNowChanged: updateCache()
                onShowHoverNowChanged: updateCache()
                onShowReactiveNowChanged: updateCache()
                onShowKeymapNowChanged: updateCache()
                Connections {
                    target: win
                    function onHoveredKeyChanged() { stageReadout.updateCache(); }
                    function onToastTextChanged() { stageReadout.updateCache(); }
                    function onKeyColorsChanged() { stageReadout.updateCache(); }
                    function onSelectedKeyIndexChanged() { stageReadout.updateCache(); }
                }

                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 18
                spacing: 7
                opacity: active ? 1.0 : 0.0
                Behavior on opacity { NumberAnimation { duration: 150 } }

                Rectangle {
                    visible: stageReadout.cachedHasSwatch
                    width: 10; height: 10; radius: 5
                    color: stageReadout.cachedSwatch
                    border.color: win.colBorder; border.width: 1
                }
                Label {
                    font.pixelSize: 12
                    color: stageReadout.cachedIsError ? "#ff453a"
                         : stageReadout.cachedIsToast ? win.colText : win.colMuted
                    text: stageReadout.cachedText
                }
            }
        }
    }

    // ------------------------------------------------------------------ Save Profile Dialog
    Dialog {
        id: saveProfileDialog
        title: "Save Lighting Profile"
        modal: true
        anchors.centerIn: parent
        width: 340
        leftPadding: 20; rightPadding: 20; topPadding: 8; bottomPadding: 16
        standardButtons: Dialog.Ok | Dialog.Cancel
        header: Label { text: saveProfileDialog.title; font.bold: true; font.pixelSize: 15; leftPadding: 20; rightPadding: 20; topPadding: 16; bottomPadding: 6 }

        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label {
                text: "Profile name"
                color: win.colMuted
            }
            TextField {
                id: profileNameInput
                Layout.fillWidth: true
                placeholderText: "e.g. Coding, Gaming, Night…"
                onAccepted: saveProfileDialog.accept()
            }
        }

        onOpened: profileNameInput.forceActiveFocus()
        onAccepted: {
            var name = profileNameInput.text.trim();
            if (name.length > 0) {
                bridge.saveProfile(name, win.currentUiState());
                showToast("Saved profile \"" + name + "\"", false);
            }
        }
    }

    // ------------------------------------------------------------------ Device Info / Specs Dialog
    Dialog {
        id: specsDialog
        title: bridge.deviceName + " — Specifications"
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width - 80, 520)
        height: Math.min(win.height - 80, Math.max(300, specsList.length * 40 + 132))
        leftPadding: 20; rightPadding: 20; topPadding: 8; bottomPadding: 16
        standardButtons: Dialog.Close
        header: Label { text: specsDialog.title; font.bold: true; font.pixelSize: 15; leftPadding: 20; rightPadding: 20; topPadding: 16; bottomPadding: 6 }

        property var specsList: []
        function openSpecs() {
            specsList = bridge.deviceSpecs();
            open();
        }

        ListView {
            id: specsView
            anchors.fill: parent
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: specsDialog.specsList
            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                width: specsView.width
                height: Math.max(38, specRow.implicitHeight + 16)

                RowLayout {
                    id: specRow
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.rightMargin: 12
                    spacing: 16

                    Label {
                        text: modelData.label
                        color: win.colMuted
                        font.pixelSize: 13
                        Layout.preferredWidth: 140
                        elide: Text.ElideRight
                    }
                    Label {
                        text: modelData.value
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        font.pixelSize: 13
                        font.bold: modelData.label === "USB ID"
                        font.family: modelData.label === "USB ID" ? "monospace" : ""
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: win.colBorderSoft
                    visible: index < specsDialog.specsList.length - 1
                }
            }
        }
    }

    // ------------------------------------------------------------------ Settings Dialog
    Dialog {
        id: settingsDialog
        title: "Settings"
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width - 64, 740)
        height: Math.min(win.height - 64, 540)
        leftPadding: 20; rightPadding: 20; topPadding: 8; bottomPadding: 16
        standardButtons: Dialog.Close
        header: Label { text: settingsDialog.title; font.bold: true; font.pixelSize: 15; leftPadding: 20; rightPadding: 20; topPadding: 16; bottomPadding: 6 }

        property int pageIndex: 0
        property var hidList: []
        onOpened: hidList = bridge.detectedHidDevices()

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
                        { title: "Display & Presets", icon: "preferences-desktop-display" },
                        { title: "Diagnostics", icon: "utilities-system-monitor" }
                    ]
                    delegate: ItemDelegate {
                        Layout.fillWidth: true
                        text: modelData.title
                        icon.name: modelData.icon
                        highlighted: settingsDialog.pageIndex === index
                        onClicked: settingsDialog.pageIndex = index
                    }
                }

                Item { Layout.fillHeight: true }
            }

            Rectangle {
                Layout.fillHeight: true
                width: 1
                color: win.colBorderSoft
            }

            // Right content stack
            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.leftMargin: 18
                clip: true
                currentIndex: settingsDialog.pageIndex

                // Page 0: General
                ColumnLayout {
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

                    Rectangle { Layout.fillWidth: true; height: 1; color: win.colBorderSoft }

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

                    Item { Layout.fillHeight: true }
                }

                // Page 1: Display & Presets
                ColumnLayout {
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

                    Rectangle { Layout.fillWidth: true; height: 1; color: win.colBorderSoft }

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
                                showToast("Presets reloaded", false);
                            }
                        }
                        Button {
                            icon.name: "applications-graphics"
                            text: "Open Preset Lab…"
                            onClicked: {
                                settingsDialog.close();
                                presetLabDialog.openLab();
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }

                    Item { Layout.fillHeight: true }
                }

                // Page 2: Diagnostics
                ColumnLayout {
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            text: "Diagnostics"
                            font.pixelSize: 15
                            font.bold: true
                            Layout.fillWidth: true
                        }
                        Button {
                            icon.name: "view-refresh"
                            text: "Rescan"
                            onClicked: settingsDialog.hidList = bridge.detectedHidDevices()
                        }
                    }

                    Label {
                        visible: settingsDialog.hidList.length === 0
                        Layout.fillWidth: true
                        text: "No vendor HID interfaces found. Check USB connection and udev rules."
                        wrapMode: Text.WordWrap
                        color: win.colMuted
                    }

                    ListView {
                        id: diagView
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        visible: settingsDialog.hidList.length > 0
                        model: settingsDialog.hidList
                        ScrollBar.vertical: ScrollBar {}

                        delegate: Item {
                            width: diagView.width
                            height: 52

                            RowLayout {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.rightMargin: 12
                                spacing: 12

                                Label {
                                    text: modelData.name
                                    font.bold: true
                                    font.pixelSize: 13
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                }
                                Label {
                                    text: modelData.vidPid + "  ·  " + modelData.usage
                                    font.family: "monospace"
                                    font.pixelSize: 12
                                    color: win.colMuted
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 1
                                color: win.colBorderSoft
                                visible: index < settingsDialog.hidList.length - 1
                            }
                        }
                    }
                }
            }
        }
    }

    PresetLabDialog {
        id: presetLabDialog
        colText: win.colText
        colMuted: win.colMuted
        colBorder: win.colBorder
        colBorderSoft: win.colBorderSoft
        colAccent: win.colAccent
        onToastRequested: (msg, isErr) => win.showToast(msg, isErr)
        onPreviewPresetRequested: (devId) => {
            if (bridge.hasDevice && bridge.deviceId === devId && !bridge.isOfflinePreview) {
                bridge.reloadPresets();
            } else {
                bridge.openOfflinePreset(devId);
            }
        }
    }

    ColorDialog {
        id: picker
        title: "Brush colour"
        onAccepted: win.brush = win.hexOf(selectedColor)
    }
    ColorDialog {
        id: effectPicker
        title: "Effect colour"
        onAccepted: {
            win.colorful = false;
            win.effectColor = win.hexOf(selectedColor);
        }
    }
}
