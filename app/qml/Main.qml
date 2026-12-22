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
    readonly property var swatches: ["#ff3b30", "#ff9500", "#ffcc00", "#34c759", "#00c7be", "#30b0c7",
                                     "#0a84ff", "#5e5ce6", "#bf5af2", "#ff2d92", "#ffffff", "#000000"]
    property string brush: "#ff3b30"
    property string effectColor: "#0a84ff"
    property bool busy: false
    property string transport: "none"      // wired | dongle | none
    property int battery: -1
    property string toastText: ""
    property bool toastError: false
    readonly property bool hasPendingDriver: !!bridge.pendingDriver && !!bridge.pendingDriver.backend && bridge.pendingDriver.backend.length > 0
    property int brightness: 5
    property int effectId: 6
    property int speed: 3
    property int direction: 0
    property bool colorful: false
    property bool eyedropperMode: false
    property bool initialProbeDone: false
    property bool restoringState: false

    // Mode keys shared by availableTabs and activeMode
    readonly property string modePerKey: "perkey"
    readonly property string modeEffects: "effects"
    readonly property string modeActuation: "actuation"
    readonly property string modeKeymap: "keymap"
    readonly property string modeDevice: "device"
    readonly property string transportWired: "wired"
    readonly property string transportDongle: "dongle"

    // Timing (milliseconds)
    readonly property int toastTimeoutMs: 2800
    readonly property int sessionSaveDelayMs: 450
    readonly property int liveApplyDelayMs: 120
    readonly property int lutMixDurationMs: 200

    // "#000000" turns an LED fully off; used by the Clear/erase paths.
    readonly property string ledOffColor: "#000000"

    readonly property color connectionDotColor: {
        if (win.transport === win.transportWired) return "#34c759";
        if (win.transport === win.transportDongle) return "#0a84ff";
        if (win.busy) return "#ffcc00";
        return bridge.isOfflinePreview ? "#bf5af2" : "#ff453a";
    }
    readonly property string connectionStatusText: {
        if (win.transport === win.transportWired) return "USB wired";
        if (win.transport === win.transportDongle) return "2.4 GHz" + (win.battery >= 0 ? " · " + win.battery + "%" : "");
        return bridge.isOfflinePreview ? "Offline preview" : "Disconnected";
    }

    // Dynamic tabs derived from active device capabilities
    readonly property var availableTabs: {
        const tabs = [];
        if (bridge.hasPerKeyRgb) tabs.push({ key: win.modePerKey, title: "Per-key" });
        if (bridge.hasEffects) tabs.push({ key: win.modeEffects, title: "Effects" });
        if (bridge.hasActuation || bridge.hasRapidTrigger) tabs.push({ key: win.modeActuation, title: "Actuation" });
        if (bridge.hasKeymap) tabs.push({ key: win.modeKeymap, title: "Keymap" });
        if (bridge.hasSocd || bridge.hasPollingRate || bridge.profileCount > 0) tabs.push({ key: win.modeDevice, title: "Device" });
        return tabs;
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
    readonly property var socdModeNames: ["Neutral", "Last Input", "Key A", "Key B"]
    readonly property var socdModeOptions: ["Neutral (both cancel)", "Last Input Priority", "Key A Priority", "Key B Priority"]

    function loadActuationEditorFromKey(keyIndex) {
        const actuationKeys = bridge.actuationData;
        if (keyIndex >= 0 && keyIndex < actuationKeys.length) {
            const entry = actuationKeys[keyIndex];
            win.actPointMm = entry.actuationMm;
            win.rtEnabled = !!entry.rapidTrigger;
            win.rtPressMm = entry.rtPressMm;
            win.rtReleaseMm = entry.rtReleaseMm;
            win.dzEnabled = !!entry.deadzoneEnabled;
            win.dzTopMm = entry.deadzoneTopMm;
            win.dzBottomMm = entry.deadzoneBottomMm;
        }
    }
    function toggleActKey(keyIndex, additive) {
        let selected = win.selectedActKeys.slice();
        if (additive) {
            const selectedPos = selected.indexOf(keyIndex);
            if (selectedPos >= 0) selected.splice(selectedPos, 1);
            else selected.push(keyIndex);
        } else {
            selected = (selected.length === 1 && selected[0] === keyIndex) ? [] : [keyIndex];
        }
        win.selectedActKeys = selected;
        if (selected.length > 0) loadActuationEditorFromKey(selected[selected.length - 1]);
    }
    function selectKeysByLabels(labels) {
        const selected = [];
        for (let keyIndex = 0; keyIndex < win.keyLabels.length; keyIndex++) {
            if (labels.indexOf(win.keyLabels[keyIndex]) >= 0) selected.push(keyIndex);
        }
        win.selectedActKeys = selected;
        if (selected.length > 0) loadActuationEditorFromKey(selected[0]);
    }

    // VIA keymap state
    property int currentLayer: 0
    property int selectedKeyIndex: -1
    property var keymapLabels: []
    property string keycodeFilter: ""

    // ---- active theme palette & chrome tokens (System/Native or built-in/custom theme)
    readonly property color colText: theme.colText
    readonly property color colBase: theme.colBase
    readonly property color colDark: theme.colDark
    readonly property color colLight: theme.colLight
    readonly property color colAccent: theme.colAccent
    readonly property color colBorder: theme.colBorder
    readonly property color colBorderSoft: theme.colBorderSoft
    readonly property color colMuted: theme.colMuted
    readonly property color colSidebar: theme.colSidebar
    readonly property color colStageTop: theme.colStageTop
    readonly property color colStageBot: theme.colStageBot
    readonly property int uiRadius: theme.radius
    readonly property int swatchRadius: theme.swatchRadius
    readonly property bool classicBevel: theme.classicBevel

    function alpha(c, a) { return Qt.rgba(c.r, c.g, c.b, a); }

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
        function channelHex(v) {
            const hex = Math.round(Math.max(0, Math.min(1, v)) * 255).toString(16);
            return hex.length < 2 ? "0" + hex : hex;
        }
        return "#" + channelHex(c.r) + channelHex(c.g) + channelHex(c.b);
    }
    function showToast(message, isError) {
        win.toastText = message;
        win.toastError = !!isError;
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
    function applyUiState(state) {
        if (!state) return;
        win.restoringState = true;
        if (state.brush !== undefined) win.brush = state.brush;
        if (state.effectColor !== undefined) win.effectColor = state.effectColor;
        if (state.brightness !== undefined) win.brightness = state.brightness;
        if (state.effectId !== undefined) win.effectId = state.effectId;
        if (state.speed !== undefined) win.speed = state.speed;
        if (state.direction !== undefined) win.direction = state.direction;
        if (state.colorful !== undefined) win.colorful = !!state.colorful;
        if (state.mode !== undefined) {
            for (let tabIndex = 0; tabIndex < win.availableTabs.length; tabIndex++) {
                if (win.availableTabs[tabIndex].key === state.mode) {
                    win.tab = tabIndex;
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
                && win.activeMode === win.modeEffects && win.transport === win.transportWired && bridge.liveApply) {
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

    function paint(keyIndex) { if (keyIndex >= 0 && keyColors[keyIndex] !== brush) bridge.setColor(keyIndex, brush); }
    function erase(keyIndex) { if (keyIndex >= 0 && keyColors[keyIndex] !== win.ledOffColor) bridge.setColor(keyIndex, win.ledOffColor); }
    function eyedrop(keyIndex) {
        if (keyIndex >= 0 && keyIndex < keyColors.length && keyColors[keyIndex]) {
            win.brush = keyColors[keyIndex];
            win.eyedropperMode = false;
            showToast("Picked " + keyColors[keyIndex], false);
        }
    }
    function syncEffectPreview() {
        bridge.setEffectPreview(win.effectId, win.effectColor, win.speed, win.direction, win.colorful);
    }
    function syncCurrentEffectObj() {
        for (let effectIndex = 0; effectIndex < effectsModel.count; effectIndex++) {
            const effect = effectsModel.get(effectIndex);
            if (effect.id === win.effectId) {
                win.currentEffectObj = {
                    isOff: effect.isOff, alwaysRainbow: effect.alwaysRainbow,
                    usesSpeed: effect.usesSpeed, usesDirection: effect.usesDirection,
                    isReactive: effect.isReactive, hasPreview: effect.hasPreview
                };
                if (effectBox.currentIndex !== effectIndex) effectBox.currentIndex = effectIndex;
                return;
            }
        }
    }
    function reloadDeviceData() {
        const layout = bridge.layout();
        const slots = [], labels = [];
        for (let keyIndex = 0; keyIndex < layout.length; keyIndex++) {
            slots.push(layout[keyIndex].slot);
            labels.push(layout[keyIndex].label);
        }
        win.keyLayout = layout;
        win.keySlots = slots;
        win.keyLabels = labels;
        win.keyRects = bridge.keyRects();

        effectsModel.clear();
        const effects = bridge.effects();
        let effectFound = false;
        for (let effectIndex = 0; effectIndex < effects.length; effectIndex++) {
            effectsModel.append(effects[effectIndex]);
            if (effects[effectIndex].id === win.effectId) effectFound = true;
        }
        if (!effectFound && effects.length > 0) win.effectId = effects[0].id;
        syncCurrentEffectObj();

        if (win.tab >= win.availableTabs.length) win.tab = 0;
        win.selectedKeyIndex = -1;

        if (bridge.hasDevice && bridge.restoreSession) {
            const session = bridge.loadSessionState();
            if (session && Object.keys(session).length > 0) applyUiState(session);
        }

        if (bridge.hasKeymap && !bridge.isOfflinePreview) bridge.readKeymapLayer(win.currentLayer);
        bridge.previewActive = bridge.hasDevice && (win.activeMode === win.modeEffects);
        syncEffectPreview();
    }

    onTabChanged: {
        if (modeTabs.count > 0 && win.tab >= 0 && win.tab < modeTabs.count && modeTabs.currentIndex !== win.tab) {
            modeTabs.currentIndex = win.tab;
        }
    }
    onActiveModeChanged: {
        win.eyedropperMode = false;
        bridge.previewActive = bridge.hasDevice && (win.activeMode === win.modeEffects);
        if (win.activeMode !== win.modeActuation && bridge.liveTravelActive) bridge.liveTravelActive = false;
        if (win.activeMode === win.modeEffects) syncEffectPreview();
        if (win.activeMode === win.modeKeymap && bridge.hasKeymap && !bridge.isOfflinePreview) bridge.readKeymapLayer(win.currentLayer);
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
    Shortcut { sequences: [StandardKey.Undo]; enabled: bridge.hasDevice && win.activeMode === win.modePerKey && bridge.canUndo; onActivated: bridge.undo() }
    Shortcut { sequences: [StandardKey.Redo, "Ctrl+Y"]; enabled: bridge.hasDevice && win.activeMode === win.modePerKey && bridge.canRedo; onActivated: bridge.redo() }
    Shortcut { sequence: "Ctrl+,"; onActivated: settingsDialog.open() }
    Shortcut { sequence: "Ctrl+L"; onActivated: presetLabDialog.openLab() }

    ListModel { id: effectsModel }

    Timer { id: toastTimer; interval: win.toastTimeoutMs; onTriggered: win.toastText = "" }
    Timer { id: sessionSaveTimer; interval: win.sessionSaveDelayMs; onTriggered: bridge.saveSessionState(win.currentUiState()) }
    Timer {
        id: liveApplyTimer
        interval: win.liveApplyDelayMs
        onTriggered: {
            if (bridge.hasDevice && !bridge.isOfflinePreview && win.activeMode === win.modeEffects
                    && win.transport === win.transportWired && bridge.liveApply && !win.busy) {
                bridge.applyEffect(win.effectId, win.effectColor, win.brightness, win.speed, win.direction, win.colorful);
            }
        }
    }
    NumberAnimation { id: mixAnim; target: artKb; property: "mixT"; from: 0; to: 1; duration: win.lutMixDurationMs; easing.type: Easing.OutCubic }

    Connections {
        target: bridge
        function onDeviceChanged() { win.reloadDeviceData(); }
        function onColorsReset(list) { win.keyColors = list; win.scheduleSessionSave(); }
        function onColorChanged(index, hex) {
            const updatedColors = win.keyColors.slice();
            updatedColors[index] = hex;
            win.keyColors = updatedColors;
            win.scheduleSessionSave();
        }
        function onLutChanged() { if (!artKb.previewMode) mixAnim.restart(); }
        function onBusyChanged(isBusy) { win.busy = isBusy; }
        function onTransportChanged(kind, batteryLevel) {
            win.transport = kind;
            win.battery = batteryLevel;
        }
        function onKeymapLayerLoaded(layer, labels) {
            if (layer === win.currentLayer) win.keymapLabels = labels;
        }
        function onExternalUiStateChanged(state) {
            win.applyUiState(state);
        }
        function onJobDone(operation, succeeded, message) {
            if (operation === "probe") win.initialProbeDone = true;
            if (operation === "install_driver" && succeeded && driverInstallDialog.opened) {
                driverInstallDialog.close();
            }
            if (operation !== "probe" || (!succeeded && bridge.hasDevice)) {
                if (message && message.length > 0) showToast(message, !succeeded);
            }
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
            width: Math.min(parent.width - 80, 480)
            spacing: 12

            // Keyboard emblem
            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                width: 64; height: 64; radius: 16
                color: win.hasPendingDriver ? win.alpha(win.colAccent, 0.14) : win.alpha(win.colText, 0.06)
                border.color: win.hasPendingDriver ? win.alpha(win.colAccent, 0.35) : win.colBorderSoft
                border.width: 1

                ToolButton {
                    anchors.centerIn: parent
                    enabled: false
                    icon.name: "input-keyboard"
                    icon.color: "transparent"
                    icon.width: 32; icon.height: 32
                    opacity: 0.9
                }
            }

            Label {
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: !win.initialProbeDone
                    ? "Scanning for keyboards…"
                    : win.hasPendingDriver
                        ? (bridge.pendingDriver.boardName + " detected")
                        : "No keyboard detected"
                font.pixelSize: 20
                font.bold: true
            }

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: win.colMuted
                font.pixelSize: 13
                text: !win.initialProbeDone
                    ? "Checking USB devices…"
                    : win.hasPendingDriver
                        ? ("Needs the " + bridge.pendingDriver.backend + " driver.")
                        : "Plug in a supported USB keyboard, or check udev permissions."
            }

            // Primary actions
            Row {
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 8
                spacing: 10

                Button {
                    visible: win.hasPendingDriver
                    highlighted: true
                    enabled: !win.busy
                    icon.name: "download"
                    text: "Install driver…"
                    onClicked: bridge.reopenDriverPrompt()
                }

                Button {
                    highlighted: !win.hasPendingDriver
                    enabled: !win.busy
                    icon.name: "view-refresh"
                    text: "Scan again"
                    ToolTip.visible: hovered
                    ToolTip.text: "Rescan USB devices and prompt to install compatible drivers"
                    onClicked: bridge.refresh(true)
                }

                Button {
                    visible: !win.hasPendingDriver
                    enabled: !win.busy
                    icon.name: "download"
                    text: "Fetch online"
                    ToolTip.visible: hovered
                    ToolTip.text: "Refresh online presets, VIA definitions, and check compatible drivers"
                    onClicked: bridge.fetchOnlineDefinitions(true)
                }
            }

            // Secondary actions
            Row {
                Layout.alignment: Qt.AlignHCenter
                spacing: 6

                ToolButton {
                    visible: win.hasPendingDriver
                    enabled: !win.busy
                    icon.name: "download"
                    text: "Fetch online"
                    display: AbstractButton.TextBesideIcon
                    ToolTip.visible: hovered
                    ToolTip.text: "Refresh online presets, VIA definitions, and driver metadata"
                    onClicked: bridge.fetchOnlineDefinitions(true)
                }

                ToolButton {
                    icon.name: "applications-graphics"
                    icon.color: "transparent"
                    text: "Presets && Lab"
                    display: AbstractButton.TextBesideIcon
                    onClicked: presetLabDialog.openLab()
                }

                ToolButton {
                    icon.name: "help-about"
                    text: "Request support"
                    display: AbstractButton.TextBesideIcon
                    onClicked: requestSupportDialog.openDialog()
                }
            }

            // Standard progress & status feedback (single progress owner: hidden while a modal owns progress)
            Item {
                Layout.fillWidth: true
                Layout.topMargin: 6
                implicitHeight: 44
                readonly property bool showEmptyProgress: win.busy && !driverInstallDialog.opened && !presetLabDialog.opened

                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width, 300)
                    spacing: 6
                    visible: parent.showEmptyProgress

                    ProgressBar {
                        Layout.fillWidth: true
                        indeterminate: bridge.busyProgress < 0
                        from: 0
                        to: 1
                        value: bridge.busyProgress >= 0 ? bridge.busyProgress : 0
                    }

                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        font.pixelSize: 12
                        color: win.colMuted
                        text: bridge.busyMessage.length > 0 ? bridge.busyMessage : "Working…"
                    }
                }

                Label {
                    anchors.centerIn: parent
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    visible: !parent.showEmptyProgress && !win.busy && win.toastText.length > 0
                    font.pixelSize: 12
                    color: win.toastError ? "#ff453a" : win.colMuted
                    text: win.toastText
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

                        CompactToolButton {
                            icon.name: "applications-graphics"
                            icon.color: "transparent"
                            ToolTip.visible: hovered
                            ToolTip.text: "Preset Lab (Ctrl+L)"
                            onClicked: presetLabDialog.openLab()
                        }

                        CompactToolButton {
                            icon.name: "documentinfo"
                            ToolTip.visible: hovered
                            ToolTip.text: "Keyboard specs & info"
                            onClicked: specsDialog.openSpecs()
                        }

                        CompactToolButton {
                            icon.name: "configure"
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
                            color: win.connectionDotColor
                        }
                        Label {
                            Layout.fillWidth: true
                            text: win.connectionStatusText
                            color: win.colMuted
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                        MiniToolButton {
                            visible: bridge.hasBattery && !bridge.isOfflinePreview
                            icon.name: "view-refresh"
                            ToolTip.visible: hovered
                            ToolTip.text: "Refresh battery"
                            onClicked: bridge.readBattery()
                        }
                        MiniToolButton {
                            visible: bridge.isOfflinePreview
                            icon.name: "view-refresh"
                            ToolTip.visible: hovered
                            ToolTip.text: "Scan for hardware"
                            onClicked: bridge.refresh(true)
                        }
                        MiniToolButton {
                            visible: bridge.isOfflinePreview
                            icon.name: "window-close"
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
                                const clampedTab = Math.max(0, Math.min(win.tab, count - 1));
                                if (currentIndex !== clampedTab) currentIndex = clampedTab;
                                if (win.tab !== clampedTab) win.tab = clampedTab;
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

                HDivider {}

                // ---- mode-specific controls
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.margins: 18

                    // ---- Mode: Per-key
                    ColumnLayout {
                        anchors.fill: parent
                        visible: win.activeMode === win.modePerKey
                        spacing: 12

                        // Named profiles row
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            ComboBox {
                                Layout.fillWidth: true
                                model: bridge.profileNames.length > 0 ? bridge.profileNames : ["No saved profiles"]
                                enabled: bridge.profileNames.length > 0
                                currentIndex: {
                                    const profileIndex = bridge.profileNames.indexOf(bridge.activeProfile);
                                    return profileIndex >= 0 ? profileIndex : 0;
                                }
                                onActivated: (profileIndex) => {
                                    if (profileIndex >= 0 && profileIndex < bridge.profileNames.length) {
                                        const profileName = bridge.profileNames[profileIndex];
                                        const profileState = bridge.loadProfile(profileName);
                                        win.applyUiState(profileState);
                                        showToast("Loaded profile \"" + profileName + "\"", false);
                                    }
                                }
                            }
                            CompactToolButton {
                                icon.name: "document-save"
                                enabled: bridge.activeProfile.length > 0
                                ToolTip.visible: hovered
                                ToolTip.text: "Update \"" + bridge.activeProfile + "\""
                                onClicked: {
                                    bridge.saveProfile(bridge.activeProfile, win.currentUiState());
                                    showToast("Saved profile \"" + bridge.activeProfile + "\"", false);
                                }
                            }
                            CompactToolButton {
                                icon.name: "list-add"
                                ToolTip.visible: hovered
                                ToolTip.text: "Save as new profile…"
                                onClicked: {
                                    profileNameInput.text = "";
                                    saveProfileDialog.open();
                                }
                            }
                            CompactToolButton {
                                icon.name: "edit-delete"
                                enabled: bridge.activeProfile.length > 0
                                ToolTip.visible: hovered
                                ToolTip.text: "Delete profile"
                                onClicked: {
                                    const profileName = bridge.activeProfile;
                                    bridge.deleteProfile(profileName);
                                    showToast("Deleted profile \"" + profileName + "\"", false);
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
                                    SelectableSwatch {
                                        anchors.centerIn: parent
                                        width: 30; height: 30
                                        radius: win.swatchRadius
                                        swatchColor: modelData
                                        selected: win.brush.toLowerCase() === modelData.toLowerCase()
                                        onPicked: { win.eyedropperMode = false; win.brush = modelData; }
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
                                Layout.fillWidth: true
                                text: win.brush
                                font.family: "monospace"
                                selectByMouse: true
                                validator: RegularExpressionValidator { regularExpression: /^#?[0-9a-fA-F]{6}$/ }
                                onEditingFinished: if (acceptableInput) win.brush = (text.charAt(0) === "#" ? text : "#" + text).toLowerCase()
                            }
                            CompactToolButton {
                                icon.name: "color-picker"
                                icon.color: "transparent"
                                checkable: true
                                checked: win.eyedropperMode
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
                            CompactToolButton {
                                icon.name: "edit-undo"
                                enabled: bridge.canUndo
                                ToolTip.visible: hovered
                                ToolTip.text: "Undo (Ctrl+Z)"
                                onClicked: bridge.undo()
                            }
                            CompactToolButton {
                                icon.name: "edit-redo"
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
                                onClicked: bridge.fillAll(win.ledOffColor)
                            }
                        }

                        Item { Layout.fillHeight: true }
                    }

                    // ---- Mode: Effects
                    ColumnLayout {
                        anchors.fill: parent
                        visible: win.activeMode === win.modeEffects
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
                                    delegate: SelectableSwatch {
                                        swatchColor: modelData
                                        enabled: win.fxUsesColor
                                        opacity: enabled ? 1.0 : 0.35
                                        selected: !win.fxIsRainbow && win.effectColor.toLowerCase() === modelData.toLowerCase()
                                        onPicked: {
                                            win.colorful = false;
                                            win.effectColor = modelData;
                                        }
                                    }
                                }
                                Item { Layout.fillWidth: true }
                            }
                        }

                        LevelSliderRow {
                            label: "Speed"
                            enabled: win.fxUsesSpeed
                            opacity: enabled ? 1.0 : 0.40
                            value: win.speed
                            onValuePicked: (rounded) => win.speed = rounded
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
                            visible: win.transport === win.transportWired && !bridge.isOfflinePreview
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
                            text: (win.transport === win.transportWired && !bridge.isOfflinePreview && bridge.liveApply)
                                ? "Changes apply live on your keyboard."
                                : "Static colour preview — firmware effect runs on keyboard."
                        }

                        Item { Layout.fillHeight: true }
                    }

                    // ---- Mode: Actuation & Rapid Trigger (Hall-Effect)
                    ScrollView {
                        anchors.fill: parent
                        visible: win.activeMode === win.modeActuation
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
                            MillimetreSlider {
                                title: "Actuation point"
                                from: bridge.minTravelMm
                                to: bridge.maxTravelMm
                                stepSize: Math.max(0.05, bridge.travelStepMm)
                                value: win.actPointMm
                                onValuePicked: (mm) => win.actPointMm = mm
                            }

                            // Rapid Trigger
                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: bridge.hasRapidTrigger
                                spacing: 6

                                HDivider {}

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

                                    MillimetreSlider {
                                        title: "Press sensitivity"
                                        from: Math.max(0.05, bridge.travelStepMm)
                                        to: Math.min(2.0, bridge.maxTravelMm)
                                        value: win.rtPressMm
                                        onValuePicked: (mm) => win.rtPressMm = mm
                                    }

                                    MillimetreSlider {
                                        title: "Release sensitivity"
                                        from: Math.max(0.05, bridge.travelStepMm)
                                        to: Math.min(2.0, bridge.maxTravelMm)
                                        value: win.rtReleaseMm
                                        onValuePicked: (mm) => win.rtReleaseMm = mm
                                    }
                                }
                            }

                            // Deadzone
                            ColumnLayout {
                                Layout.fillWidth: true
                                visible: bridge.hasDeadzone
                                spacing: 6

                                HDivider {}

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

                                    MillimetreSlider {
                                        title: "Top deadzone"
                                        from: 0.0; to: 1.0
                                        value: win.dzTopMm
                                        onValuePicked: (mm) => win.dzTopMm = mm
                                    }

                                    MillimetreSlider {
                                        title: "Bottom deadzone"
                                        from: 0.0; to: 1.0
                                        value: win.dzBottomMm
                                        onValuePicked: (mm) => win.dzBottomMm = mm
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
                        visible: win.activeMode === win.modeDevice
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
                                    onActivated: (rateIndex) => {
                                        if (rateIndex >= 0 && rateIndex < bridge.pollingRates.length) {
                                            bridge.setPollingRate(bridge.pollingRates[rateIndex]);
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

                                HDivider {}

                                RowLayout {
                                    Layout.fillWidth: true
                                    Label { text: "SOCD / Snap Tap"; font.bold: true; Layout.fillWidth: true }
                                    Button {
                                        text: "A + D"
                                        implicitHeight: 26
                                        onClicked: {
                                            const indexA = win.keyLabels.indexOf("A");
                                            const indexD = win.keyLabels.indexOf("D");
                                            if (indexA >= 0 && indexD >= 0) {
                                                bridge.addSocdPair(indexA, indexD, win.socdMode);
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
                                        onActivated: (keyIndex) => win.socdKeyA = keyIndex
                                    }
                                    Label { text: "+"; color: win.colMuted }
                                    ComboBox {
                                        id: socdComboB
                                        Layout.fillWidth: true
                                        model: win.keyLabels
                                        currentIndex: win.socdKeyB >= 0 ? win.socdKeyB : Math.max(0, win.keyLabels.indexOf("D"))
                                        onActivated: (keyIndex) => win.socdKeyB = keyIndex
                                    }
                                }

                                ComboBox {
                                    Layout.fillWidth: true
                                    model: win.socdModeOptions
                                    currentIndex: win.socdMode
                                    onActivated: (modeIndex) => win.socdMode = modeIndex
                                }

                                Button {
                                    Layout.fillWidth: true
                                    highlighted: true
                                    text: "Add SOCD Pair"
                                    onClicked: {
                                        const keyA = socdComboA.currentIndex;
                                        const keyB = socdComboB.currentIndex;
                                        if (keyA >= 0 && keyB >= 0 && keyA !== keyB) {
                                            bridge.addSocdPair(keyA, keyB, win.socdMode);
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
                                        Label {
                                            Layout.fillWidth: true
                                            font.pixelSize: 12
                                            text: (win.keyLabels[modelData.keyA] || "?") + " + " + (win.keyLabels[modelData.keyB] || "?")
                                                  + " · " + (win.socdModeNames[modelData.mode] || ("Mode " + modelData.mode))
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
                        visible: win.activeMode === win.modeKeymap
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Label { text: "Layer"; Layout.preferredWidth: 52 }
                            ComboBox {
                                Layout.fillWidth: true
                                model: {
                                    const layers = [];
                                    for (let layerIndex = 0; layerIndex < Math.max(1, bridge.layerCount); layerIndex++) {
                                        layers.push("Layer " + layerIndex);
                                    }
                                    return layers;
                                }
                                currentIndex: win.currentLayer
                                onActivated: (layerIndex) => {
                                    win.currentLayer = layerIndex;
                                    bridge.readKeymapLayer(layerIndex);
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
                    visible: win.activeMode === win.modePerKey || win.activeMode === win.modeEffects
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.margins: 18
                    Layout.topMargin: 12
                    spacing: 10
                    visible: win.activeMode === win.modePerKey || win.activeMode === win.modeEffects

                    LevelSliderRow {
                        label: "Brightness"
                        enabled: !(win.activeMode === win.modeEffects && win.fxIsOff)
                        opacity: enabled ? 1.0 : 0.40
                        value: win.brightness
                        onValuePicked: (rounded) => win.brightness = rounded
                    }

                    Button {
                        Layout.fillWidth: true
                        implicitHeight: 38
                        highlighted: true
                        icon.name: "dialog-ok-apply"
                        enabled: !win.busy && !bridge.isOfflinePreview && !(win.activeMode === win.modeEffects && win.transport === win.transportDongle)
                        text: bridge.isOfflinePreview ? "Offline preview"
                            : (win.activeMode === win.modeEffects && win.transport === win.transportDongle) ? "USB cable required"
                            : "Apply"
                        onClicked: {
                            if (win.activeMode === win.modePerKey) bridge.applyPerKey(win.brightness);
                            else bridge.applyEffect(win.effectId, win.effectColor, win.brightness, win.speed, win.direction, win.colorful);
                        }
                    }

                    Button {
                        Layout.fillWidth: true
                        visible: win.activeMode === win.modePerKey && bridge.hasReadBack
                        icon.name: "download"
                        text: "Read from keyboard"
                        enabled: !win.busy && !bridge.isOfflinePreview && win.transport !== win.transportDongle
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
                previewMode: win.activeMode === win.modeEffects
                keymapMode: win.activeMode === win.modeKeymap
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
                visible: !bridge.hasArtPack
                anchors.fill: parent
                anchors.leftMargin: 36
                anchors.rightMargin: 36
                anchors.topMargin: 32
                anchors.bottomMargin: 48
                layout: win.keyLayout
                colors: win.activeMode === win.modeEffects ? bridge.previewColors : win.keyColors
                keymapLabels: win.keymapLabels
                actuationData: bridge.actuationData
                liveTravel: bridge.liveTravel
                maxTravelMm: bridge.maxTravelMm
                selectedIndices: win.selectedActKeys
                selectedIndex: win.selectedKeyIndex
                brightness: win.brightness
                previewMode: win.activeMode === win.modeEffects
                keymapMode: win.activeMode === win.modeKeymap
                actuationMode: win.activeMode === win.modeActuation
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
                readonly property bool toastVisible: win.toastText.length > 0
                readonly property bool eyedropperHintVisible: !toastVisible && win.activeMode === win.modePerKey && win.eyedropperMode
                readonly property bool hoverHintVisible: !toastVisible && !eyedropperHintVisible && win.activeMode === win.modePerKey && win.hoveredKey >= 0
                readonly property bool reactiveHintVisible: !toastVisible && win.activeMode === win.modeEffects && win.fxIsReactive
                readonly property bool keymapHintVisible: !toastVisible && win.activeMode === win.modeKeymap && win.selectedKeyIndex >= 0
                readonly property bool readoutVisible: toastVisible || eyedropperHintVisible || hoverHintVisible || reactiveHintVisible || keymapHintVisible

                property string cachedText: ""
                property color cachedSwatch: "transparent"
                property bool cachedHasSwatch: false
                property bool cachedIsToast: false
                property bool cachedIsError: false
                readonly property color readoutColor: cachedIsError ? "#ff453a"
                                                      : win.classicBevel ? "#ffffff"
                                                      : cachedIsToast ? win.colText : win.colMuted

                function commitReadout(text, swatch, hasSwatch, isToast, isError) {
                    cachedText = text;
                    cachedSwatch = swatch;
                    cachedHasSwatch = hasSwatch;
                    cachedIsToast = isToast;
                    cachedIsError = isError;
                }

                function updateCache() {
                    if (win.toastText.length > 0) {
                        commitReadout(win.toastText, cachedSwatch, false, true, win.toastError);
                    } else if (win.activeMode === win.modePerKey && win.eyedropperMode) {
                        const hovered = win.hoveredKey;
                        const hasHovered = hovered >= 0;
                        commitReadout(
                            hasHovered
                                ? ("Pick " + (win.keyLabels[hovered] || "") + " (" + (win.keyColors[hovered] || "") + ")")
                                : "Click any key to pick its colour",
                            hasHovered ? (win.keyColors[hovered] || "transparent") : "transparent",
                            hasHovered, false, false);
                    } else if (win.activeMode === win.modePerKey && win.hoveredKey >= 0) {
                        const hovered = win.hoveredKey;
                        commitReadout(
                            (win.keyLabels[hovered] || "") + "  " + (win.keyColors[hovered] || ""),
                            win.keyColors[hovered] || "transparent", true, false, false);
                    } else if (win.activeMode === win.modeEffects && win.fxIsReactive) {
                        commitReadout("Click any key to trigger", cachedSwatch, false, false, false);
                    } else if (win.activeMode === win.modeKeymap && win.selectedKeyIndex >= 0) {
                        const selected = win.selectedKeyIndex;
                        const keyLabel = (selected < win.keymapLabels.length && win.keymapLabels[selected])
                            ? win.keymapLabels[selected] : (win.keyLabels[selected] || "");
                        commitReadout("Selected: " + keyLabel, cachedSwatch, false, false, false);
                    }
                }

                onToastVisibleChanged: updateCache()
                onEyedropperHintVisibleChanged: updateCache()
                onHoverHintVisibleChanged: updateCache()
                onReactiveHintVisibleChanged: updateCache()
                onKeymapHintVisibleChanged: updateCache()
                Connections {
                    target: win
                    function onHoveredKeyChanged() { stageReadout.updateCache(); }
                    function onToastTextChanged() { stageReadout.updateCache(); }
                    function onKeyColorsChanged() { stageReadout.updateCache(); }
                    function onSelectedKeyIndexChanged() { stageReadout.updateCache(); }
                    function onKeymapLabelsChanged() { stageReadout.updateCache(); }
                }

                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 18
                spacing: 7
                opacity: readoutVisible ? 1.0 : 0.0
                Behavior on opacity { NumberAnimation { duration: 150 } }

                Rectangle {
                    visible: stageReadout.cachedHasSwatch
                    width: 10; height: 10; radius: 5
                    color: stageReadout.cachedSwatch
                    border.color: win.colBorder; border.width: 1
                }
                Label {
                    font.pixelSize: 12
                    color: stageReadout.readoutColor
                    text: stageReadout.cachedText
                }
            }

            // Dedicated floating progress pill for background keyboard artwork download
            Rectangle {
                visible: bridge.presetDownloading
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.margins: 16
                width: 210
                implicitHeight: presetDlCol.implicitHeight + 18
                radius: Math.min(8, win.uiRadius)
                color: win.colSidebar
                border.color: win.colBorder
                border.width: 1

                ColumnLayout {
                    id: presetDlCol
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 5

                    Label {
                        Layout.fillWidth: true
                        font.pixelSize: 11
                        color: win.colMuted
                        elide: Text.ElideRight
                        text: "Downloading keyboard art…"
                    }

                    ProgressBar {
                        Layout.fillWidth: true
                        indeterminate: bridge.presetDownloadProgress < 0
                        from: 0
                        to: 1
                        value: bridge.presetDownloadProgress >= 0 ? bridge.presetDownloadProgress : 0
                    }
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
        header: DialogTitleLabel { text: saveProfileDialog.title }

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
            const profileName = profileNameInput.text.trim();
            if (profileName.length > 0) {
                bridge.saveProfile(profileName, win.currentUiState());
                showToast("Saved profile \"" + profileName + "\"", false);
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
        header: DialogTitleLabel { text: specsDialog.title }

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
                id: specItem
                readonly property bool isUsbId: modelData.label === "USB ID"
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
                        font.bold: specItem.isUsbId
                        font.family: specItem.isUsbId ? "monospace" : ""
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
        header: DialogTitleLabel { text: settingsDialog.title }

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
                            border.color: win.colBorder
                            border.width: 1
                        }

                        Label {
                            Layout.fillWidth: true
                            font.pixelSize: 12
                            color: win.colMuted
                            elide: Text.ElideRight
                            text: "Detected: " + bridge.systemAccentHex + " (" + bridge.systemPaletteSource + ")"
                        }

                        Button {
                            text: "Sync Now"
                            enabled: bridge.hasDevice && !bridge.isOfflinePreview && !win.busy
                            onClicked: bridge.syncWithSystemTheme()
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        font.pixelSize: 11
                        color: win.colMuted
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
                                    readonly property bool selected: theme.currentThemeId === modelData.id
                                    color: selected ? win.alpha(win.colAccent, 0.14) : win.colBase
                                    border.width: selected ? 2 : 1
                                    border.color: selected ? win.colAccent : win.colBorder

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
                                text: "Restart Linux Keyboards to load native " + theme.currentThemeName + " controls."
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
        colBase: win.colBase
        colBorder: win.colBorder
        colMuted: win.colMuted
        colBorderSoft: win.colBorderSoft
        colAccent: win.colAccent
        uiRadius: win.uiRadius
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
        title: "Install Driver"
        modal: true
        anchors.centerIn: parent
        width: Math.min(win.width - 64, 420)
        leftPadding: 20; rightPadding: 20; topPadding: 8; bottomPadding: 18
        closePolicy: bridge.driverInstalling ? Popup.NoAutoClose : (Popup.CloseOnEscape | Popup.CloseOnPressOutside)
        header: DialogTitleLabel { text: driverInstallDialog.title }

        property string driverBackend: ""
        property string boardName: ""
        property string deviceId: ""
        property string sha256: ""
        property int sizeBytes: 0
        property string previewImageUrl: ""
        property bool installAccepted: false
        property bool shaCopied: false

        Timer {
            id: shaCopiedTimer
            interval: 1600
            onTriggered: driverInstallDialog.shaCopied = false
        }

        onClosed: {
            if (!installAccepted && driverBackend.length > 0 && !bridge.driverInstalling) {
                bridge.dismissDriverInstall(driverBackend);
            }
            installAccepted = false;
            shaCopied = false;
        }

        Connections {
            target: bridge
            function onDriverInstallPrompt(backend, boardName, deviceId, sha256, sizeBytes, previewImageUrl) {
                driverInstallDialog.driverBackend = backend;
                driverInstallDialog.boardName = boardName;
                driverInstallDialog.deviceId = deviceId;
                driverInstallDialog.sha256 = sha256;
                driverInstallDialog.sizeBytes = sizeBytes;
                driverInstallDialog.previewImageUrl = previewImageUrl || "";
                driverInstallDialog.installAccepted = false;
                driverInstallDialog.shaCopied = false;
                if (!driverInstallDialog.opened) driverInstallDialog.open();
            }
        }

        ColumnLayout {
            width: parent.width
            spacing: 12

            // Android app-install style header: keyboard preview on left, name + USB ID + size on right
            RowLayout {
                Layout.fillWidth: true
                spacing: 14

                Rectangle {
                    Layout.preferredWidth: 108
                    Layout.preferredHeight: 54
                    radius: Math.min(8, win.uiRadius)
                    color: win.colBase
                    border.color: win.colBorder
                    border.width: 1
                    clip: true

                    Image {
                        id: driverPreviewImg
                        anchors.fill: parent
                        anchors.margins: 4
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        source: driverInstallDialog.previewImageUrl
                    }

                    BusyIndicator {
                        anchors.centerIn: parent
                        implicitWidth: 20
                        implicitHeight: 20
                        running: visible
                        visible: driverInstallDialog.previewImageUrl.length > 0 && driverPreviewImg.status === Image.Loading
                    }

                    Label {
                        anchors.centerIn: parent
                        text: "No image"
                        font.pixelSize: 11
                        color: win.colMuted
                        visible: driverInstallDialog.previewImageUrl.length === 0 || driverPreviewImg.status === Image.Error
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Label {
                            text: driverInstallDialog.boardName
                            font.pixelSize: 15
                            font.bold: true
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        Label {
                            text: driverInstallDialog.deviceId.replace("_", ":")
                            font.family: "monospace"
                            font.pixelSize: 11
                            color: win.colMuted
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        font.pixelSize: 12
                        color: win.colMuted
                        elide: Text.ElideRight
                        text: "lk-driver-" + driverInstallDialog.driverBackend + " · "
                            + Math.max(1, Math.round(driverInstallDialog.sizeBytes / 1024)) + " KB"
                    }
                }
            }

            // Small clickable-to-copy SHA-256 line
            Label {
                Layout.fillWidth: true
                font.family: "monospace"
                font.pixelSize: 10
                color: driverInstallDialog.shaCopied ? win.colAccent : win.colMuted
                elide: Text.ElideMiddle
                text: driverInstallDialog.shaCopied
                    ? "SHA-256 copied to clipboard"
                    : ("SHA-256: " + driverInstallDialog.sha256)

                ToolTip.visible: shaMouse.containsMouse
                ToolTip.text: "Click to copy SHA-256"

                MouseArea {
                    id: shaMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        bridge.copyToClipboard(driverInstallDialog.sha256);
                        driverInstallDialog.shaCopied = true;
                        shaCopiedTimer.restart();
                    }
                }
            }

            // Inline error banner (shown on failure so user can retry)
            Rectangle {
                Layout.fillWidth: true
                visible: !bridge.driverInstalling && bridge.driverInstallError.length > 0
                implicitHeight: errLbl.implicitHeight + 14
                radius: Math.min(6, win.uiRadius)
                color: Qt.rgba(1.0, 0.27, 0.23, 0.12)
                border.color: Qt.rgba(1.0, 0.27, 0.23, 0.45)
                border.width: 1

                Label {
                    id: errLbl
                    anchors.fill: parent
                    anchors.margins: 7
                    wrapMode: Text.WordWrap
                    font.pixelSize: 12
                    color: "#ff453a"
                    text: bridge.driverInstallError
                }
            }

            // Bottom action slot: swaps between [Not now / Install] and [ProgressBar + Cancel X]
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 2
                visible: bridge.driverInstalling
                spacing: 8

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    ProgressBar {
                        Layout.fillWidth: true
                        indeterminate: bridge.busyProgress < 0
                        from: 0
                        to: 1
                        value: bridge.busyProgress >= 0 ? bridge.busyProgress : 0
                    }

                    Label {
                        Layout.fillWidth: true
                        font.pixelSize: 11
                        color: win.colMuted
                        elide: Text.ElideRight
                        text: bridge.busyMessage.length > 0 ? bridge.busyMessage : "Downloading…"
                    }
                }

                CompactToolButton {
                    icon.name: "window-close"
                    ToolTip.visible: hovered
                    ToolTip.text: "Cancel download"
                    Accessible.name: "Cancel download"
                    onClicked: {
                        driverInstallDialog.installAccepted = false;
                        bridge.cancelDriverInstall();
                        driverInstallDialog.close();
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 2
                visible: !bridge.driverInstalling
                spacing: 8

                Item { Layout.fillWidth: true }

                Button {
                    text: "Not now"
                    onClicked: {
                        driverInstallDialog.installAccepted = false;
                        driverInstallDialog.close();
                    }
                }

                Button {
                    highlighted: true
                    icon.name: "download"
                    text: bridge.driverInstallError.length > 0 ? "Retry" : "Install"
                    onClicked: {
                        driverInstallDialog.installAccepted = true;
                        bridge.approveDriverInstall(driverInstallDialog.driverBackend);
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
        header: DialogTitleLabel { text: requestSupportDialog.title }

        property var detectedList: []
        function openDialog() {
            detectedList = bridge.detectedHidDevices();
            open();
        }
        function buildIssueBody() {
            const lines = ["Detected USB HID interfaces:"];
            if (detectedList.length === 0) {
                lines.push("(none detected — check USB cable and udev rules)");
            } else {
                for (let deviceIndex = 0; deviceIndex < detectedList.length; deviceIndex++) {
                    const device = detectedList[deviceIndex];
                    lines.push("- " + device.name + " (" + device.vidPid + ") " + device.usage);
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

    // ------------------------------------------------------------------ reusable inline components
    component CompactToolButton: ToolButton {
        icon.width: 16; icon.height: 16
        implicitWidth: 30; implicitHeight: 30
        topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
        topPadding: 4; bottomPadding: 4; leftPadding: 4; rightPadding: 4
    }
    component MiniToolButton: ToolButton {
        icon.width: 14; icon.height: 14
        implicitWidth: 26; implicitHeight: 26
        topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
        topPadding: 2; bottomPadding: 2; leftPadding: 2; rightPadding: 2
    }
    component DialogTitleLabel: Label {
        font.bold: true; font.pixelSize: 15
        leftPadding: 20; rightPadding: 20; topPadding: 16; bottomPadding: 6
    }
    component HDivider: Rectangle {
        Layout.fillWidth: true; height: 1; color: win.colBorderSoft
    }
    component MillimetreSlider: ColumnLayout {
        id: mmSlider
        property string title
        property real value
        property real from
        property real to
        property real stepSize: 0.05
        signal valuePicked(real millimetres)
        Layout.fillWidth: true
        spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: mmSlider.title; Layout.fillWidth: true }
            Label { text: mmSlider.value.toFixed(2) + " mm"; font.bold: true }
        }
        Slider {
            Layout.fillWidth: true
            from: mmSlider.from; to: mmSlider.to; stepSize: mmSlider.stepSize
            value: mmSlider.value
            onMoved: mmSlider.valuePicked(Math.round(value * 100) / 100)
        }
    }
    component LevelSliderRow: RowLayout {
        id: levelRow
        property string label
        property int value
        signal valuePicked(int newValue)
        Layout.fillWidth: true
        spacing: 10
        Label { text: levelRow.label; Layout.preferredWidth: 68 }
        Slider {
            Layout.fillWidth: true
            from: 0; to: 5; stepSize: 1; snapMode: Slider.SnapAlways
            value: levelRow.value
            onMoved: levelRow.valuePicked(Math.round(value))
        }
        Label { text: levelRow.value; font.bold: true; Layout.preferredWidth: 16; horizontalAlignment: Text.AlignRight }
    }
    component SelectableSwatch: Rectangle {
        id: swatchRoot
        property string swatchColor
        property bool selected: false
        signal picked()
        width: 26; height: 26; radius: Math.min(width / 2, win.swatchRadius)
        color: swatchColor
        border.width: selected ? 3 : 1; border.color: selected ? win.colAccent : win.colBorder
        Behavior on border.width { NumberAnimation { duration: 100 } }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: swatchRoot.picked() }
    }
}
