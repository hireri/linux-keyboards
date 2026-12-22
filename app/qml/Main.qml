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
    color: theme.colWindow
    palette.window: theme.colWindow
    palette.windowText: theme.colText
    palette.base: theme.colBase
    palette.alternateBase: theme.colAlternateBase
    palette.button: theme.colButton
    palette.buttonText: theme.colButtonText
    palette.text: theme.colText
    palette.highlight: theme.colAccent
    palette.highlightedText: theme.colOnAccent
    palette.dark: theme.colDark
    palette.mid: theme.colMid
    palette.light: theme.colLight
    palette.toolTipBase: theme.colToolTipBase
    palette.toolTipText: theme.colToolTipText
    palette.link: theme.colLink
    palette.placeholderText: theme.colMuted
    palette.disabled.windowText: theme.colDisabledText
    palette.disabled.text: theme.colDisabledText
    palette.disabled.buttonText: theme.colDisabledText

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
        if (bridge.hasActuation || bridge.hasRapidTrigger) t.push({ key: "actuation", title: "Actuation" });
        if (bridge.hasKeymap) t.push({ key: "keymap", title: "Keymap" });
        if (bridge.hasSocd || bridge.hasPollingRate || bridge.profileCount > 0) t.push({ key: "device", title: "Device" });
        return t;
    }
    property int tab: 0
    readonly property string activeMode: (tab >= 0 && tab < availableTabs.length) ? availableTabs[tab].key : ""

    // Hall-Effect Actuation & SOCD UI state
    property var selectedActKeys: []
    property double actPointMm: 2.0
    property bool rtEnabled: false
    property double rtPressMm: 0.30
    property double rtReleaseMm: 0.30
    property bool dzEnabled: true
    property double dzTopMm: 0.10
    property double dzBottomMm: 0.10
    property int socdKeyA: -1
    property int socdKeyB: -1
    property int socdMode: 1

    function loadActuationEditorFromKey(idx) {
        var arr = bridge.actuationData;
        if (idx >= 0 && idx < arr.length) {
            var a = arr[idx];
            win.actPointMm = a.actuationMm;
            win.rtEnabled = !!a.rapidTrigger;
            win.rtPressMm = a.rtPressMm;
            win.rtReleaseMm = a.rtReleaseMm;
            win.dzEnabled = !!a.deadzoneEnabled;
            win.dzTopMm = a.deadzoneTopMm;
            win.dzBottomMm = a.deadzoneBottomMm;
        }
    }
    function toggleActKey(idx, additive) {
        var cur = win.selectedActKeys.slice();
        if (additive) {
            var pos = cur.indexOf(idx);
            if (pos >= 0) cur.splice(pos, 1);
            else cur.push(idx);
        } else {
            if (cur.length === 1 && cur[0] === idx) cur = [];
            else cur = [idx];
        }
        win.selectedActKeys = cur;
        if (cur.length > 0) loadActuationEditorFromKey(cur[cur.length - 1]);
    }
    function selectKeysByLabels(labels) {
        var out = [];
        for (var i = 0; i < win.keyLabels.length; i++) {
            if (labels.indexOf(win.keyLabels[i]) >= 0) out.push(i);
        }
        win.selectedActKeys = out;
        if (out.length > 0) loadActuationEditorFromKey(out[0]);
    }

    // VIA keymap state
    property int currentLayer: 0
    property int selectedKeyIndex: -1
    property var keymapLabels: []
    property string keycodeFilter: ""

    // ---- active theme palette & chrome tokens (System/Native or built-in/custom theme)
    readonly property color colWindow: theme.colWindow
    readonly property color colText: theme.colText
    readonly property color colBase: theme.colBase
    readonly property color colDark: theme.colDark
    readonly property color colLight: theme.colLight
    readonly property color colAccent: theme.colAccent
    readonly property color colOnAccent: theme.colOnAccent
    readonly property color colBorder: theme.colBorder
    readonly property color colBorderSoft: theme.colBorderSoft
    readonly property color colMuted: theme.colMuted
    readonly property color colSidebar: theme.colSidebar
    readonly property color colStageTop: theme.colStageTop
    readonly property color colStageBot: theme.colStageBot
    readonly property int uiRadius: theme.radius
    readonly property int swatchRadius: theme.swatchRadius
    readonly property bool classicBevel: theme.classicBevel
    readonly property bool stageIsDark: lumC(colStageBot) < 0.45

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
        if (win.activeMode !== "actuation" && bridge.liveTravelActive) bridge.liveTravelActive = false;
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
                    icon.color: "transparent"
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
                text: "Connect a Galaxy 70, QMK/VIA, or Hall-Effect keyboard. If it's already plugged in, check udev permissions."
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
                    enabled: !win.busy
                    icon.name: "download"
                    text: "Fetch online"
                    ToolTip.visible: hovered
                    ToolTip.text: "Download VIA definitions & presets once for plugged-in USB keyboards"
                    onClicked: bridge.fetchOnlineDefinitions(true)
                }

                Button {
                    icon.name: "applications-graphics"
                    icon.color: "transparent"
                    text: "Presets & Lab"
                    onClicked: presetLabDialog.openLab()
                }

                Button {
                    icon.name: "input-keyboard"
                    text: "Preview HERO 68 HE"
                    onClicked: bridge.openOfflineDevice("bytetech_he")
                }

                Button {
                    icon.name: "help-about"
                    text: "Request keyboard support"
                    onClicked: requestSupportDialog.openDialog()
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
                            icon.color: "transparent"
                            icon.width: 16; icon.height: 16
                            implicitWidth: 30; implicitHeight: 30
                            topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                            topPadding: 4; bottomPadding: 4; leftPadding: 4; rightPadding: 4
                            ToolTip.visible: hovered
                            ToolTip.text: "Preset Lab (Ctrl+L)"
                            onClicked: presetLabDialog.openLab()
                        }

                        ToolButton {
                            icon.name: "documentinfo"
                            icon.width: 16; icon.height: 16
                            implicitWidth: 30; implicitHeight: 30
                            topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                            topPadding: 4; bottomPadding: 4; leftPadding: 4; rightPadding: 4
                            ToolTip.visible: hovered
                            ToolTip.text: "Keyboard specs & info"
                            onClicked: specsDialog.openSpecs()
                        }

                        ToolButton {
                            icon.name: "configure"
                            icon.width: 16; icon.height: 16
                            implicitWidth: 30; implicitHeight: 30
                            topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                            topPadding: 4; bottomPadding: 4; leftPadding: 4; rightPadding: 4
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
                            icon.width: 14; icon.height: 14
                            implicitWidth: 26; implicitHeight: 26
                            topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                            topPadding: 2; bottomPadding: 2; leftPadding: 2; rightPadding: 2
                            ToolTip.visible: hovered
                            ToolTip.text: "Refresh battery"
                            onClicked: bridge.readBattery()
                        }
                        ToolButton {
                            visible: bridge.isOfflinePreview
                            icon.name: "view-refresh"
                            icon.width: 14; icon.height: 14
                            implicitWidth: 26; implicitHeight: 26
                            topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                            topPadding: 2; bottomPadding: 2; leftPadding: 2; rightPadding: 2
                            ToolTip.visible: hovered
                            ToolTip.text: "Scan for hardware"
                            onClicked: bridge.refresh()
                        }
                        ToolButton {
                            visible: bridge.isOfflinePreview
                            icon.name: "window-close"
                            icon.width: 14; icon.height: 14
                            implicitWidth: 26; implicitHeight: 26
                            topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                            topPadding: 2; bottomPadding: 2; leftPadding: 2; rightPadding: 2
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
                                icon.width: 16; icon.height: 16
                                implicitWidth: 30; implicitHeight: 30
                                topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                                topPadding: 4; bottomPadding: 4; leftPadding: 4; rightPadding: 4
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
                                icon.width: 16; icon.height: 16
                                implicitWidth: 30; implicitHeight: 30
                                topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                                topPadding: 4; bottomPadding: 4; leftPadding: 4; rightPadding: 4
                                ToolTip.visible: hovered
                                ToolTip.text: "Save as new profile…"
                                onClicked: {
                                    profileNameInput.text = "";
                                    saveProfileDialog.open();
                                }
                            }
                            ToolButton {
                                icon.name: "edit-delete"
                                icon.width: 16; icon.height: 16
                                implicitWidth: 30; implicitHeight: 30
                                topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                                topPadding: 4; bottomPadding: 4; leftPadding: 4; rightPadding: 4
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
                                        width: 30; height: 30; radius: win.swatchRadius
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
                                width: 28; height: 28; radius: Math.min(6, win.uiRadius)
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
                                icon.color: "transparent"
                                icon.width: 16; icon.height: 16
                                checkable: true
                                checked: win.eyedropperMode
                                implicitWidth: 30; implicitHeight: 30
                                topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                                topPadding: 4; bottomPadding: 4; leftPadding: 4; rightPadding: 4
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
                                icon.width: 16; icon.height: 16
                                implicitWidth: 30; implicitHeight: 30
                                topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                                topPadding: 4; bottomPadding: 4; leftPadding: 4; rightPadding: 4
                                enabled: bridge.canUndo
                                ToolTip.visible: hovered
                                ToolTip.text: "Undo (Ctrl+Z)"
                                onClicked: bridge.undo()
                            }
                            ToolButton {
                                icon.name: "edit-redo"
                                icon.width: 16; icon.height: 16
                                implicitWidth: 30; implicitHeight: 30
                                topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                                topPadding: 4; bottomPadding: 4; leftPadding: 4; rightPadding: 4
                                enabled: bridge.canRedo
                                ToolTip.visible: hovered
                                ToolTip.text: "Redo (Ctrl+Y)"
                                onClicked: bridge.redo()
                            }
                            Item { Layout.fillWidth: true }
                            Button {
                                icon.name: "color-management"
                                icon.color: "transparent"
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
                                icon.color: "transparent"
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
                                    width: 28; height: 28; radius: Math.min(6, win.uiRadius)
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
                                    width: 26; height: 26; radius: Math.min(13, win.swatchRadius)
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
                                        width: 26; height: 26; radius: Math.min(13, win.swatchRadius)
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

                    // ---- Mode: Actuation & Rapid Trigger (Hall-Effect)
                    ScrollView {
                        anchors.fill: parent
                        visible: win.activeMode === "actuation"
                        clip: true
                        contentWidth: availableWidth

                        ColumnLayout {
                            width: parent.width
                            spacing: 12

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Label {
                                    text: win.selectedActKeys.length > 0
                                          ? (win.selectedActKeys.length + " key(s) selected")
                                          : "All keys"
                                    font.bold: true
                                    Layout.fillWidth: true
                                }
                                Button {
                                    text: "WASD"
                                    implicitHeight: 26
                                    onClicked: win.selectKeysByLabels(["W", "A", "S", "D"])
                                }
                                Button {
                                    text: "All"
                                    implicitHeight: 26
                                    onClicked: win.selectedActKeys = []
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                font.pixelSize: 11
                                color: win.colMuted
                                text: "Click a key on the keyboard to edit it, or Ctrl+click to select multiple keys. Leave empty to apply to all keys."
                            }

                            // Actuation point
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: "Actuation point"; Layout.fillWidth: true }
                                    Label { text: win.actPointMm.toFixed(2) + " mm"; font.bold: true }
                                }
                                Slider {
                                    Layout.fillWidth: true
                                    from: bridge.minTravelMm
                                    to: bridge.maxTravelMm
                                    stepSize: Math.max(0.05, bridge.travelStepMm)
                                    value: win.actPointMm
                                    onMoved: win.actPointMm = Math.round(value * 100) / 100
                                }
                            }

                            // Rapid Trigger
                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: bridge.hasRapidTrigger
                                spacing: 6

                                Rectangle { Layout.fillWidth: true; height: 1; color: win.colBorderSoft }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: "Rapid Trigger"; font.bold: true; Layout.fillWidth: true }
                                    Switch {
                                        checked: win.rtEnabled
                                        onToggled: win.rtEnabled = checked
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    enabled: win.rtEnabled
                                    opacity: enabled ? 1.0 : 0.45
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: "Press sensitivity"; Layout.fillWidth: true }
                                        Label { text: win.rtPressMm.toFixed(2) + " mm"; font.bold: true }
                                    }
                                    Slider {
                                        Layout.fillWidth: true
                                        from: Math.max(0.05, bridge.travelStepMm)
                                        to: Math.min(2.0, bridge.maxTravelMm)
                                        stepSize: 0.05
                                        value: win.rtPressMm
                                        onMoved: win.rtPressMm = Math.round(value * 100) / 100
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: "Release sensitivity"; Layout.fillWidth: true }
                                        Label { text: win.rtReleaseMm.toFixed(2) + " mm"; font.bold: true }
                                    }
                                    Slider {
                                        Layout.fillWidth: true
                                        from: Math.max(0.05, bridge.travelStepMm)
                                        to: Math.min(2.0, bridge.maxTravelMm)
                                        stepSize: 0.05
                                        value: win.rtReleaseMm
                                        onMoved: win.rtReleaseMm = Math.round(value * 100) / 100
                                    }
                                }
                            }

                            // Deadzone
                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: bridge.hasDeadzone
                                spacing: 6

                                Rectangle { Layout.fillWidth: true; height: 1; color: win.colBorderSoft }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: "Deadzone"; font.bold: true; Layout.fillWidth: true }
                                    Switch {
                                        checked: win.dzEnabled
                                        onToggled: win.dzEnabled = checked
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    enabled: win.dzEnabled
                                    opacity: enabled ? 1.0 : 0.45
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: "Top deadzone"; Layout.fillWidth: true }
                                        Label { text: win.dzTopMm.toFixed(2) + " mm"; font.bold: true }
                                    }
                                    Slider {
                                        Layout.fillWidth: true
                                        from: 0.0; to: 1.0; stepSize: 0.05
                                        value: win.dzTopMm
                                        onMoved: win.dzTopMm = Math.round(value * 100) / 100
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Label { text: "Bottom deadzone"; Layout.fillWidth: true }
                                        Label { text: win.dzBottomMm.toFixed(2) + " mm"; font.bold: true }
                                    }
                                    Slider {
                                        Layout.fillWidth: true
                                        from: 0.0; to: 1.0; stepSize: 0.05
                                        value: win.dzBottomMm
                                        onMoved: win.dzBottomMm = Math.round(value * 100) / 100
                                    }
                                }
                            }

                            // Live travel visualizer toggle
                            RowLayout {
                                Layout.fillWidth: true
                                visible: bridge.hasLiveTravel
                                Label { text: "Live travel test"; Layout.fillWidth: true }
                                Switch {
                                    enabled: !bridge.isOfflinePreview
                                    checked: bridge.liveTravelActive
                                    onToggled: bridge.liveTravelActive = checked
                                }
                            }

                            Button {
                                Layout.fillWidth: true
                                implicitHeight: 36
                                highlighted: true
                                icon.name: "dialog-ok-apply"
                                enabled: !win.busy
                                text: win.selectedActKeys.length > 0
                                      ? ("Apply to " + win.selectedActKeys.length + " key(s)")
                                      : "Apply to all keys"
                                onClicked: bridge.applyActuation(
                                    win.selectedActKeys, win.actPointMm, win.rtEnabled,
                                    win.rtPressMm, win.rtReleaseMm, win.dzTopMm, win.dzBottomMm, win.dzEnabled)
                            }

                            Button {
                                Layout.fillWidth: true
                                icon.name: "download"
                                text: "Read from keyboard"
                                enabled: !win.busy && !bridge.isOfflinePreview
                                onClicked: bridge.readActuation()
                            }
                        }
                    }

                    // ---- Mode: Device / Performance & SOCD
                    ScrollView {
                        anchors.fill: parent
                        visible: win.activeMode === "device"
                        clip: true
                        contentWidth: availableWidth

                        ColumnLayout {
                            width: parent.width
                            spacing: 12

                            // Onboard profiles
                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: bridge.profileCount > 0
                                spacing: 6
                                Label { text: "Onboard Profile"; font.bold: true }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Repeater {
                                        model: bridge.profileCount
                                        delegate: Button {
                                            Layout.fillWidth: true
                                            text: "P" + (index + 1)
                                            highlighted: bridge.activeProfileSlot === index
                                            onClicked: bridge.setActiveProfileSlot(index)
                                        }
                                    }
                                }
                            }

                            // Polling rate
                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: bridge.hasPollingRate
                                spacing: 6
                                Label { text: "USB Polling Rate"; font.bold: true }
                                ComboBox {
                                    Layout.fillWidth: true
                                    model: bridge.pollingRates
                                    displayText: bridge.pollingRate + " Hz"
                                    currentIndex: Math.max(0, bridge.pollingRates.indexOf(bridge.pollingRate))
                                    delegate: ItemDelegate {
                                        width: parent.width
                                        text: modelData + " Hz"
                                        highlighted: parent.highlightedIndex === index
                                    }
                                    onActivated: (idx) => {
                                        if (idx >= 0 && idx < bridge.pollingRates.length) {
                                            bridge.setPollingRate(bridge.pollingRates[idx]);
                                        }
                                    }
                                }
                            }

                            // Hardware toggles
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: "Win Lock"; Layout.fillWidth: true }
                                    Switch {
                                        checked: bridge.winLock
                                        onToggled: bridge.setWinLock(checked)
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: "Mac Mode"; Layout.fillWidth: true }
                                    Switch {
                                        checked: bridge.macMode
                                        onToggled: bridge.setMacMode(checked)
                                    }
                                }
                            }

                            // SOCD / Snap Tap
                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: bridge.hasSocd
                                spacing: 8

                                Rectangle { Layout.fillWidth: true; height: 1; color: win.colBorderSoft }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: "SOCD / Snap Tap"; font.bold: true; Layout.fillWidth: true }
                                    Button {
                                        text: "A + D"
                                        implicitHeight: 26
                                        onClicked: {
                                            var idxA = win.keyLabels.indexOf("A");
                                            var idxD = win.keyLabels.indexOf("D");
                                            if (idxA >= 0 && idxD >= 0) {
                                                bridge.addSocdPair(idxA, idxD, win.socdMode);
                                            }
                                        }
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    ComboBox {
                                        id: socdComboA
                                        Layout.fillWidth: true
                                        model: win.keyLabels
                                        currentIndex: win.socdKeyA >= 0 ? win.socdKeyA : Math.max(0, win.keyLabels.indexOf("A"))
                                        onActivated: (idx) => win.socdKeyA = idx
                                    }
                                    Label { text: "+"; color: win.colMuted }
                                    ComboBox {
                                        id: socdComboB
                                        Layout.fillWidth: true
                                        model: win.keyLabels
                                        currentIndex: win.socdKeyB >= 0 ? win.socdKeyB : Math.max(0, win.keyLabels.indexOf("D"))
                                        onActivated: (idx) => win.socdKeyB = idx
                                    }
                                }

                                ComboBox {
                                    Layout.fillWidth: true
                                    model: ["Neutral (both cancel)", "Last Input Priority", "Key A Priority", "Key B Priority"]
                                    currentIndex: win.socdMode
                                    onActivated: (idx) => win.socdMode = idx
                                }

                                Button {
                                    Layout.fillWidth: true
                                    highlighted: true
                                    text: "Add SOCD Pair"
                                    onClicked: {
                                        var a = socdComboA.currentIndex;
                                        var b = socdComboB.currentIndex;
                                        if (a >= 0 && b >= 0 && a !== b) {
                                            bridge.addSocdPair(a, b, win.socdMode);
                                        } else {
                                            win.showToast("Pick two different keys", true);
                                        }
                                    }
                                }

                                Repeater {
                                    model: bridge.socdPairs
                                    delegate: RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6
                                        readonly property var modeNames: ["Neutral", "Last Input", "Key A", "Key B"]
                                        Label {
                                            Layout.fillWidth: true
                                            font.pixelSize: 12
                                            text: (win.keyLabels[modelData.keyA] || "?") + " + " + (win.keyLabels[modelData.keyB] || "?")
                                                  + " · " + (modeNames[modelData.mode] || ("Mode " + modelData.mode))
                                        }
                                        ToolButton {
                                            icon.name: "edit-delete"
                                            implicitWidth: 26; implicitHeight: 26
                                            onClicked: bridge.removeSocdPair(modelData.keyA, modelData.keyB)
                                        }
                                    }
                                }
                            }
                        }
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
                    visible: win.activeMode === "perkey" || win.activeMode === "effects"
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.margins: 18
                    Layout.topMargin: 12
                    spacing: 10
                    visible: win.activeMode === "perkey" || win.activeMode === "effects"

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

        // Crisp separator (3D etched groove in classic Win9x mode)
        Item {
            Layout.fillHeight: true
            width: win.classicBevel ? 2 : 1
            Rectangle {
                anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom
                width: 1
                color: win.classicBevel ? win.colDark : win.colBorderSoft
            }
            Rectangle {
                visible: win.classicBevel
                anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom
                width: 1
                color: win.colLight
            }
        }

        // ============================================================ hero keyboard stage
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            gradient: Gradient {
                GradientStop { position: 0.0; color: win.colStageTop }
                GradientStop { position: 1.0; color: win.colStageBot }
            }

            // Classic Win9x sunken 3D bevel frame around the stage
            Item {
                visible: win.classicBevel
                anchors.fill: parent
                anchors.margins: 4
                z: 10
                Rectangle { anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right; height: 1; color: "#808080" }
                Rectangle { anchors.top: parent.top; anchors.left: parent.left; anchors.bottom: parent.bottom; width: 1; color: "#808080" }
                Rectangle { anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right; anchors.topMargin: 1; anchors.leftMargin: 1; anchors.rightMargin: 1; height: 1; color: "#404040" }
                Rectangle { anchors.top: parent.top; anchors.left: parent.left; anchors.bottom: parent.bottom; anchors.topMargin: 1; anchors.leftMargin: 1; anchors.bottomMargin: 1; width: 1; color: "#404040" }
                Rectangle { anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right; height: 1; color: "#ffffff" }
                Rectangle { anchors.top: parent.top; anchors.right: parent.right; anchors.bottom: parent.bottom; width: 1; color: "#ffffff" }
                Rectangle { anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right; anchors.bottomMargin: 1; anchors.leftMargin: 1; anchors.rightMargin: 1; height: 1; color: "#dfdfdf" }
                Rectangle { anchors.top: parent.top; anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.topMargin: 1; anchors.rightMargin: 1; anchors.bottomMargin: 1; width: 1; color: "#dfdfdf" }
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
                actuationData: bridge.actuationData
                liveTravel: bridge.liveTravel
                maxTravelMm: bridge.maxTravelMm
                selectedIndices: win.selectedActKeys
                selectedIndex: win.selectedKeyIndex
                brightness: win.brightness
                previewMode: win.activeMode === "effects"
                keymapMode: win.activeMode === "keymap"
                actuationMode: win.activeMode === "actuation"
                eyedropperMode: win.eyedropperMode
                onStrokeStarted: bridge.beginStroke()
                onPaintRequested: (index) => win.paint(index)
                onEraseRequested: (index) => win.erase(index)
                onEyedropRequested: (index) => win.eyedrop(index)
                onKeyTriggered: (index) => bridge.triggerPreviewKey(index)
                onKeySelected: (index) => win.selectedKeyIndex = index
                onKeyToggled: (index, additive) => win.toggleActKey(index, additive)
                onHoverIndexChanged: if (visible) win.hoveredKey = hoverIndex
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
                         : win.classicBevel ? "#ffffff"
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
                            color: win.colMuted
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
                                    radius: Math.min(8, win.uiRadius)
                                    readonly property bool active: theme.currentThemeId === modelData.id
                                    color: active ? win.alpha(win.colAccent, 0.14) : win.colBase
                                    border.width: active ? 2 : 1
                                    border.color: active ? win.colAccent : win.colBorder

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.margins: 10
                                        spacing: 10

                                        // Mini window preview thumbnail
                                        Rectangle {
                                            Layout.preferredWidth: 74
                                            Layout.preferredHeight: 54
                                            radius: modelData.classicBevel ? 0 : 5
                                            color: modelData.previewStage
                                            border.width: 1
                                            border.color: win.colBorder
                                            clip: true

                                            // Mini sidebar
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
                                            // Mini keyboard silhouette on stage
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
                                                    color: win.colAccent
                                                }
                                            }

                                            Label {
                                                text: modelData.description || modelData.author
                                                font.pixelSize: 11
                                                color: win.colMuted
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

                    // 1-click relaunch banner when switching between QQC2 control styles (e.g. Win11 / Win10)
                    Rectangle {
                        visible: theme.restartRequired
                        Layout.fillWidth: true
                        implicitHeight: restartRow.implicitHeight + 16
                        radius: Math.min(8, win.uiRadius)
                        color: win.alpha(win.colAccent, 0.14)
                        border.width: 1
                        border.color: win.colAccent

                        RowLayout {
                            id: restartRow
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 10

                            Label {
                                Layout.fillWidth: true
                                text: "Restart KeyStudio to load native " + theme.currentThemeName + " controls."
                                font.pixelSize: 12
                                wrapMode: Text.WordWrap
                            }
                            Button {
                                highlighted: true
                                icon.name: "view-refresh"
                                text: "Restart now"
                                onClicked: {
                                    if (bridge.hasDevice && bridge.restoreSession) {
                                        bridge.saveSessionState(win.currentUiState());
                                    }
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
                                showToast("Themes reloaded", false);
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: "Drop custom theme.json files in the folder"
                            font.pixelSize: 11
                            color: win.colMuted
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
                                showToast("Presets reloaded", false);
                            }
                        }
                        Button {
                            icon.name: "applications-graphics"
                            icon.color: "transparent"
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
                            text: settingsDialog.hidList.length + " interface" + (settingsDialog.hidList.length === 1 ? "" : "s")
                            font.pixelSize: 12
                            color: win.colMuted
                        }
                        Button {
                            icon.name: "view-refresh"
                            text: "Rescan"
                            onClicked: settingsDialog.hidList = bridge.detectedHidDevices()
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 240
                        radius: Math.min(8, win.uiRadius)
                        color: win.colBase
                        border.color: win.colBorder
                        border.width: 1
                        clip: true

                        Label {
                            visible: settingsDialog.hidList.length === 0
                            anchors.centerIn: parent
                            width: parent.width - 36
                            horizontalAlignment: Text.AlignHCenter
                            text: "No vendor HID interfaces found.\nCheck USB connection and udev rules."
                            wrapMode: Text.WordWrap
                            color: win.colMuted
                        }

                        ListView {
                            id: diagView
                            anchors.fill: parent
                            anchors.margins: 1
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            visible: settingsDialog.hidList.length > 0
                            model: settingsDialog.hidList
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
                                        color: win.colMuted
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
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

    // ------------------------------------------------------------------ Driver Install Consent Dialog
    Dialog {
        id: driverInstallDialog
        title: "Download Keyboard Driver"
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width - 64, 480)
        leftPadding: 20; rightPadding: 20; topPadding: 8; bottomPadding: 16
        header: Label { text: driverInstallDialog.title; font.bold: true; font.pixelSize: 15; leftPadding: 20; rightPadding: 20; topPadding: 16; bottomPadding: 6 }

        property string driverBackend: ""
        property string boardName: ""
        property string deviceId: ""
        property string sha256: ""
        property int sizeBytes: 0

        Connections {
            target: bridge
            function onDriverInstallPrompt(backend, boardName, deviceId, sha256, sizeBytes) {
                driverInstallDialog.driverBackend = backend;
                driverInstallDialog.boardName = boardName;
                driverInstallDialog.deviceId = deviceId;
                driverInstallDialog.sha256 = sha256;
                driverInstallDialog.sizeBytes = sizeBytes;
                driverInstallDialog.open();
            }
        }

        ColumnLayout {
            width: parent.width
            spacing: 10

            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: "Detected <b>" + driverInstallDialog.boardName + "</b> (<code>" + driverInstallDialog.deviceId
                    + "</code>). This keyboard uses the external <code>" + driverInstallDialog.driverBackend
                    + "</code> driver from <code>linux-keyboard-presets</code>."
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: shaCol.implicitHeight + 16
                radius: 6
                color: Qt.rgba(0, 0, 0, 0.22)
                border.color: win.colBorderSoft

                ColumnLayout {
                    id: shaCol
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 4
                    Label {
                        text: "Binary: lk-driver-" + driverInstallDialog.driverBackend + " ("
                            + Math.max(1, Math.round(driverInstallDialog.sizeBytes / 1024)) + " KB)"
                        font.family: "monospace"
                        font.pixelSize: 11
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WrapAnywhere
                        text: "SHA-256: " + driverInstallDialog.sha256
                        font.family: "monospace"
                        font.pixelSize: 10
                        color: win.colMuted
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                font.pixelSize: 11
                color: win.colMuted
                text: "The binary's SHA-256 checksum will be verified before running. You will only be asked once per driver."
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    text: "Cancel"
                    onClicked: {
                        bridge.dismissDriverInstall(driverInstallDialog.driverBackend);
                        driverInstallDialog.close();
                    }
                }
                Button {
                    highlighted: true
                    icon.name: "download"
                    text: "Download & Enable"
                    onClicked: {
                        bridge.approveDriverInstall(driverInstallDialog.driverBackend);
                        driverInstallDialog.close();
                    }
                }
            }
        }
    }

    ColorDialog {
        id: picker
        title: "Brush colour"
        onAccepted: win.brush = win.hexOf(selectedColor)
    }

    // ------------------------------------------------------------------ Request Keyboard Support Dialog
    Dialog {
        id: requestSupportDialog
        title: "Request Keyboard Support"
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width - 64, 540)
        leftPadding: 20; rightPadding: 20; topPadding: 8; bottomPadding: 16
        standardButtons: Dialog.Close
        header: Label { text: requestSupportDialog.title; font.bold: true; font.pixelSize: 15; leftPadding: 20; rightPadding: 20; topPadding: 16; bottomPadding: 6 }

        property var detectedList: []
        function openDialog() {
            detectedList = bridge.detectedHidDevices();
            open();
        }
        function buildIssueBody() {
            var lines = ["Detected USB HID interfaces:"];
            if (detectedList.length === 0) {
                lines.push("(none detected — check USB cable and udev rules)");
            } else {
                for (var i = 0; i < detectedList.length; i++) {
                    var d = detectedList[i];
                    lines.push("- " + d.name + " (" + d.vidPid + ") " + d.usage);
                }
            }
            lines.push("");
            lines.push("Run `./tools/probe_hid.sh` for full report descriptors.");
            return lines.join("\n");
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 10

            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: win.colMuted
                font.pixelSize: 12
                text: "If your keyboard uses VIA or ByteTech HE (372e), it may only need a preset. For other protocols, copy the detected device summary below and open a Keyboard Support issue."
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 150
                radius: 6
                color: Qt.rgba(0, 0, 0, 0.22)
                border.color: win.colBorderSoft
                clip: true

                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 8
                    clip: true
                    TextEdit {
                        width: parent.width
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.Wrap
                        color: win.colText
                        font.family: "monospace"
                        font.pixelSize: 11
                        text: requestSupportDialog.buildIssueBody()
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Button {
                    highlighted: true
                    icon.name: "edit-copy"
                    text: "Copy hardware info"
                    onClicked: {
                        bridge.copyToClipboard(requestSupportDialog.buildIssueBody());
                        win.showToast("Hardware info copied — paste into a Keyboard Support issue", false);
                    }
                }
                Button {
                    icon.name: "internet-web-browser"
                    text: "Open GitHub Issue"
                    onClicked: {
                        bridge.copyToClipboard(requestSupportDialog.buildIssueBody());
                        bridge.openPath("https://github.com/hireri/linux-keyboards/issues/new/choose");
                    }
                }
                Button {
                    icon.name: "applications-graphics"
                    icon.color: "transparent"
                    text: "Open Preset Lab"
                    onClicked: {
                        requestSupportDialog.close();
                        presetLabDialog.openLab();
                    }
                }
            }
        }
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
