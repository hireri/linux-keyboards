import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "dialogs"
import "tabs"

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
    property bool editingLightBar: false
    property int lbEffectId: 1
    property string lbColor: "#0a84ff"
    property int lbBrightness: 4
    property int lbSpeed: 3
    property bool lbColorful: false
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

    // Active effect metadata (keys or light bar)
    property var currentEffectObj: ({ isOff: false, alwaysRainbow: false, usesSpeed: true, usesDirection: false, isReactive: false, hasPreview: true })
    property var currentLbEffectObj: ({ isOff: false, alwaysRainbow: false, usesSpeed: true, usesDirection: false, isReactive: false, hasPreview: false })
    readonly property bool lbActive: win.activeMode === win.modeEffects && bridge.hasLightBar && win.editingLightBar
    readonly property var activeFxObj: lbActive ? currentLbEffectObj : currentEffectObj
    readonly property bool fxIsOff: !!activeFxObj.isOff
    readonly property bool fxAlwaysRainbow: !!activeFxObj.alwaysRainbow
    readonly property bool fxIsRainbow: fxAlwaysRainbow || (lbActive ? win.lbColorful : win.colorful)
    readonly property bool fxUsesColor: !fxIsOff && !fxAlwaysRainbow
    readonly property bool fxUsesSpeed: !!activeFxObj.usesSpeed
    readonly property bool fxUsesDirection: !lbActive && !!activeFxObj.usesDirection
    readonly property bool fxIsReactive: !lbActive && !!activeFxObj.isReactive
    readonly property bool fxHasPreview: !lbActive && activeFxObj.hasPreview !== false
    readonly property string activeEffectColor: lbActive ? win.lbColor : win.effectColor
    readonly property int activeEffectSpeed: lbActive ? win.lbSpeed : win.speed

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
            colorful: win.colorful,
            lbEffectId: win.lbEffectId,
            lbColor: win.lbColor,
            lbBrightness: win.lbBrightness,
            lbSpeed: win.lbSpeed,
            lbColorful: win.lbColorful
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
        if (state.lbEffectId !== undefined) win.lbEffectId = state.lbEffectId;
        if (state.lbColor !== undefined) win.lbColor = state.lbColor;
        if (state.lbBrightness !== undefined) win.lbBrightness = state.lbBrightness;
        if (state.lbSpeed !== undefined) win.lbSpeed = state.lbSpeed;
        if (state.lbColorful !== undefined) win.lbColorful = !!state.lbColorful;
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
        syncCurrentLbEffectObj();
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
    function syncCurrentLbEffectObj() {
        for (let idx = 0; idx < lightBarEffectsModel.count; idx++) {
            const effect = lightBarEffectsModel.get(idx);
            if (effect.id === win.lbEffectId) {
                win.currentLbEffectObj = {
                    isOff: effect.isOff, alwaysRainbow: effect.alwaysRainbow,
                    usesSpeed: effect.usesSpeed, usesDirection: false,
                    isReactive: false, hasPreview: false
                };
                if (lightBarEffectBox.currentIndex !== idx) lightBarEffectBox.currentIndex = idx;
                return;
            }
        }
    }
    function syncLightBarFromBridge() {
        win.restoringState = true;
        win.lbEffectId = bridge.lightBarEffectId;
        win.lbColor = bridge.lightBarColor;
        win.lbBrightness = bridge.lightBarBrightness;
        win.lbSpeed = bridge.lightBarSpeed;
        win.lbColorful = bridge.lightBarColorful;
        win.restoringState = false;
        syncCurrentLbEffectObj();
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

        lightBarEffectsModel.clear();
        if (bridge.hasLightBar) {
            const lbEffects = bridge.lightBarEffects();
            let lbFound = false;
            for (let idx = 0; idx < lbEffects.length; idx++) {
                lightBarEffectsModel.append(lbEffects[idx]);
                if (lbEffects[idx].id === win.lbEffectId) lbFound = true;
            }
            if (!lbFound && lbEffects.length > 0) win.lbEffectId = lbEffects[0].id;
            syncCurrentLbEffectObj();
        } else {
            win.editingLightBar = false;
        }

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
    onLbEffectIdChanged: { syncCurrentLbEffectObj(); scheduleSessionSave(); scheduleLiveApply(); }
    onLbColorChanged: { scheduleSessionSave(); scheduleLiveApply(); }
    onLbBrightnessChanged: { scheduleSessionSave(); scheduleLiveApply(); }
    onLbSpeedChanged: { scheduleSessionSave(); scheduleLiveApply(); }
    onLbColorfulChanged: { scheduleSessionSave(); scheduleLiveApply(); }
    onBrushChanged: scheduleSessionSave()
    onClosing: {
        if (bridge.hasDevice && bridge.restoreSession) {
            bridge.saveSessionState(win.currentUiState());
        }
    }

    // Global keyboard shortcuts
    Shortcut { sequences: [StandardKey.Undo]; enabled: bridge.hasDevice && win.activeMode === win.modePerKey && bridge.canUndo; onActivated: bridge.undo() }
    Shortcut { sequences: [StandardKey.Redo, "Ctrl+Y"]; enabled: bridge.hasDevice && win.activeMode === win.modePerKey && bridge.canRedo; onActivated: bridge.redo() }
    Shortcut { sequence: "Ctrl+,"; onActivated: win.openSettingsDialog() }
    Shortcut { sequence: "Ctrl+L"; onActivated: win.openPresetLabDialog() }

    Binding { target: bridge; property: "windowActive"; value: win.active }
    Binding { target: bridge; property: "windowHidden"; value: !win.visible || win.visibility === Window.Minimized }

    function openSettingsDialog() {
        settingsLoader.active = true;
        if (settingsLoader.item) settingsLoader.item.open();
    }
    function openPresetLabDialog() {
        presetLabLoader.active = true;
        if (presetLabLoader.item) presetLabLoader.item.openLab();
    }
    function openSpecsDialog() {
        specsLoader.active = true;
        if (specsLoader.item) specsLoader.item.openSpecs();
    }
    function openSaveProfileDialog() {
        saveProfileLoader.active = true;
        if (saveProfileLoader.item) saveProfileLoader.item.open();
    }
    function openRequestSupportDialog() {
        requestSupportLoader.active = true;
        if (requestSupportLoader.item) requestSupportLoader.item.openDialog();
    }
    function openDriverInstallDialog(backend, boardName, deviceId, sha256, sizeBytes, previewImageUrl) {
        driverInstallLoader.active = true;
        const dlg = driverInstallLoader.item;
        if (!dlg) return;
        dlg.driverBackend = backend;
        dlg.boardName = boardName;
        dlg.deviceId = deviceId;
        dlg.sha256 = sha256;
        dlg.sizeBytes = sizeBytes;
        dlg.previewImageUrl = previewImageUrl || "";
        dlg.installAccepted = false;
        dlg.shaCopied = false;
        if (!dlg.opened) dlg.open();
    }

    ListModel { id: effectsModel }
    ListModel { id: lightBarEffectsModel }

    Timer { id: toastTimer; interval: win.toastTimeoutMs; onTriggered: win.toastText = "" }
    Timer { id: sessionSaveTimer; interval: win.sessionSaveDelayMs; onTriggered: bridge.saveSessionState(win.currentUiState()) }
    Timer {
        id: liveApplyTimer
        interval: win.liveApplyDelayMs
        onTriggered: {
            if (bridge.hasDevice && !bridge.isOfflinePreview && win.activeMode === win.modeEffects
                    && win.transport === win.transportWired && bridge.liveApply && !win.busy) {
                if (win.lbActive) {
                    bridge.applyLightBar(win.lbEffectId, win.lbColor, win.lbBrightness, win.lbSpeed, win.lbColorful);
                } else {
                    bridge.applyEffect(win.effectId, win.effectColor, win.brightness, win.speed, win.direction, win.colorful);
                }
            }
        }
    }
    NumberAnimation { id: mixAnim; target: artKbLoader.item; property: "mixT"; from: 0; to: 1; duration: win.lutMixDurationMs; easing.type: Easing.OutCubic }

    Connections {
        target: bridge
        function onDeviceChanged() { win.reloadDeviceData(); }
        function onLightBarChanged() { win.syncLightBarFromBridge(); }
        function onColorsReset(list) { win.keyColors = list; win.scheduleSessionSave(); }
        function onColorChanged(index, hex) {
            const updatedColors = win.keyColors.slice();
            updatedColors[index] = hex;
            win.keyColors = updatedColors;
            win.scheduleSessionSave();
        }
        function onLutChanged() { if (artKbLoader.item && !artKbLoader.item.previewMode) mixAnim.restart(); }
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
        function onDriverInstallPrompt(backend, boardName, deviceId, sha256, sizeBytes, previewImageUrl) {
            win.openDriverInstallDialog(backend, boardName, deviceId, sha256, sizeBytes, previewImageUrl);
        }
        function onJobDone(operation, succeeded, message) {
            if (operation === "probe") win.initialProbeDone = true;
            if (operation === "install_driver" && succeeded && driverInstallLoader.item && driverInstallLoader.item.opened) {
                driverInstallLoader.item.close();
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
            onClicked: win.openSettingsDialog()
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
                    onClicked: win.openPresetLabDialog()
                }

                ToolButton {
                    icon.name: "help-about"
                    text: "Request support"
                    display: AbstractButton.TextBesideIcon
                    onClicked: win.openRequestSupportDialog()
                }
            }

            // Standard progress & status feedback (single progress owner: hidden while a modal owns progress)
            Item {
                Layout.fillWidth: true
                Layout.topMargin: 6
                implicitHeight: 44
                readonly property bool showEmptyProgress: win.busy
                    && !(driverInstallLoader.item && driverInstallLoader.item.opened)
                    && !(presetLabLoader.item && presetLabLoader.item.opened)

                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width, 300)
                    spacing: 6
                    visible: parent.showEmptyProgress

                    ProgressBar {
                        Layout.fillWidth: true
                        indeterminate: visible && bridge.busyProgress < 0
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
                            onClicked: win.openPresetLabDialog()
                        }

                        CompactToolButton {
                            icon.name: "documentinfo"
                            ToolTip.visible: hovered
                            ToolTip.text: "Keyboard specs & info"
                            onClicked: win.openSpecsDialog()
                        }

                        CompactToolButton {
                            icon.name: "configure"
                            ToolTip.visible: hovered
                            ToolTip.text: "Settings (Ctrl+,)"
                            onClicked: win.openSettingsDialog()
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
                                onClicked: win.openSaveProfileDialog()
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

                        TabBar {
                            id: effectsZoneBar
                            Layout.fillWidth: true
                            visible: bridge.hasLightBar
                            currentIndex: win.editingLightBar ? 1 : 0
                            onCurrentIndexChanged: win.editingLightBar = (currentIndex === 1)
                            TabButton { text: "Keys" }
                            TabButton { text: "Light bar" }
                        }

                        ComboBox {
                            id: effectBox
                            Layout.fillWidth: true
                            visible: !win.lbActive
                            textRole: "name"
                            model: effectsModel
                            onActivated: (idx) => { win.effectId = effectsModel.get(idx).id; }
                        }

                        ComboBox {
                            id: lightBarEffectBox
                            Layout.fillWidth: true
                            visible: win.lbActive
                            textRole: "name"
                            model: lightBarEffectsModel
                            onActivated: (idx) => { win.lbEffectId = lightBarEffectsModel.get(idx).id; }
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
                                    color: win.fxIsRainbow ? "transparent" : win.activeEffectColor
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
                                        onClicked: { effectPicker.selectedColor = win.activeEffectColor; effectPicker.open() }
                                    }
                                }
                                Label { text: "Colour"; Layout.fillWidth: true }
                                Label {
                                    text: win.fxIsRainbow ? "Rainbow" : win.activeEffectColor
                                    color: win.colMuted
                                    font.family: win.fxIsRainbow ? "" : "monospace"
                                    font.pixelSize: 12
                                }
                                Button {
                                    text: "Pick…"
                                    enabled: win.fxUsesColor
                                    onClicked: { effectPicker.selectedColor = win.activeEffectColor; effectPicker.open() }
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
                                        onClicked: {
                                            if (win.lbActive) win.lbColorful = true;
                                            else win.colorful = true;
                                        }
                                    }
                                }

                                Repeater {
                                    model: ["#ff3b30", "#ff9500", "#ffcc00", "#34c759", "#0a84ff", "#bf5af2", "#ffffff"]
                                    delegate: SelectableSwatch {
                                        swatchColor: modelData
                                        enabled: win.fxUsesColor
                                        opacity: enabled ? 1.0 : 0.35
                                        selected: !win.fxIsRainbow && win.activeEffectColor.toLowerCase() === modelData.toLowerCase()
                                        onPicked: {
                                            if (win.lbActive) {
                                                win.lbColorful = false;
                                                win.lbColor = modelData;
                                            } else {
                                                win.colorful = false;
                                                win.effectColor = modelData;
                                            }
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
                            value: win.activeEffectSpeed
                            onValuePicked: (rounded) => {
                                if (win.lbActive) win.lbSpeed = rounded;
                                else win.speed = rounded;
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            visible: !win.lbActive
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
                    Loader {
                        anchors.fill: parent
                        active: bridge.hasDevice && win.activeMode === win.modeActuation
                        visible: active
                        sourceComponent: ActuationTab {
                            colMuted: win.colMuted
                            colBorderSoft: win.colBorderSoft
                            appBusy: win.busy
                            selectedActKeys: win.selectedActKeys
                            actPointMm: win.actPointMm
                            rtEnabled: win.rtEnabled
                            rtPressMm: win.rtPressMm
                            rtReleaseMm: win.rtReleaseMm
                            dzEnabled: win.dzEnabled
                            dzTopMm: win.dzTopMm
                            dzBottomMm: win.dzBottomMm
                            onSelectKeysByLabelsRequested: (labels) => win.selectKeysByLabels(labels)
                            onClearSelectionRequested: win.selectedActKeys = []
                            onActPointMmChangedByUser: (mm) => win.actPointMm = mm
                            onRtEnabledChangedByUser: (en) => win.rtEnabled = en
                            onRtPressMmChangedByUser: (mm) => win.rtPressMm = mm
                            onRtReleaseMmChangedByUser: (mm) => win.rtReleaseMm = mm
                            onDzEnabledChangedByUser: (en) => win.dzEnabled = en
                            onDzTopMmChangedByUser: (mm) => win.dzTopMm = mm
                            onDzBottomMmChangedByUser: (mm) => win.dzBottomMm = mm
                        }
                    }

                    // ---- Mode: Device / Performance & SOCD
                    Loader {
                        anchors.fill: parent
                        active: bridge.hasDevice && win.activeMode === win.modeDevice
                        visible: active
                        sourceComponent: DeviceTab {
                            colMuted: win.colMuted
                            colBorderSoft: win.colBorderSoft
                            keyLabels: win.keyLabels
                            socdKeyA: win.socdKeyA
                            socdKeyB: win.socdKeyB
                            socdMode: win.socdMode
                            socdModeOptions: win.socdModeOptions
                            socdModeNames: win.socdModeNames
                            onSocdKeyAPicked: (k) => win.socdKeyA = k
                            onSocdKeyBPicked: (k) => win.socdKeyB = k
                            onSocdModePicked: (m) => win.socdMode = m
                            onToastRequested: (msg, isErr) => win.showToast(msg, isErr)
                        }
                    }

                    // ---- Mode: Keymap (VIA)
                    Loader {
                        anchors.fill: parent
                        active: bridge.hasDevice && win.activeMode === win.modeKeymap
                        visible: active
                        sourceComponent: KeymapTab {
                            currentLayer: win.currentLayer
                            keycodeFilter: win.keycodeFilter
                            allKeycodes: win.allKeycodes
                            selectedKeyIndex: win.selectedKeyIndex
                            appBusy: win.busy
                            onLayerChangedByUser: (layerIdx) => win.currentLayer = layerIdx
                            onFilterChangedByUser: (filterText) => win.keycodeFilter = filterText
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
                        maxValue: win.lbActive ? bridge.lightBarMaxBrightness : 5
                        value: win.lbActive ? win.lbBrightness : win.brightness
                        onValuePicked: (rounded) => {
                            if (win.lbActive) win.lbBrightness = rounded;
                            else win.brightness = rounded;
                        }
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
                            else if (win.lbActive) bridge.applyLightBar(win.lbEffectId, win.lbColor, win.lbBrightness, win.lbSpeed, win.lbColorful);
                            else bridge.applyEffect(win.effectId, win.effectColor, win.brightness, win.speed, win.direction, win.colorful);
                        }
                    }

                    Button {
                        Layout.fillWidth: true
                        visible: (win.activeMode === win.modePerKey && bridge.hasReadBack) || win.lbActive
                        icon.name: "download"
                        text: "Read from keyboard"
                        enabled: !win.busy && !bridge.isOfflinePreview && win.transport !== win.transportDongle
                        ToolTip.visible: hovered && !enabled
                        ToolTip.text: "Requires USB cable"
                        onClicked: {
                            if (win.lbActive) bridge.readLightBar();
                            else bridge.readKeys();
                        }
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

            // High-fidelity art-pack renderer (lazy-loaded only when an art pack is active)
            Loader {
                id: artKbLoader
                active: bridge.hasDevice && bridge.hasArtPack
                visible: active
                anchors.fill: parent
                anchors.leftMargin: 36
                anchors.rightMargin: 36
                anchors.topMargin: 32
                anchors.bottomMargin: 48
                sourceComponent: ArtKeyboard {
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
            }

            // Generic geometry-based fallback renderer (lazy-loaded only when no art pack is active)
            Loader {
                id: genericKbLoader
                active: bridge.hasDevice && !bridge.hasArtPack
                visible: active
                anchors.fill: parent
                anchors.leftMargin: 36
                anchors.rightMargin: 36
                anchors.topMargin: 32
                anchors.bottomMargin: 48
                sourceComponent: GenericKeyboard {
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
                        indeterminate: visible && bridge.presetDownloadProgress < 0
                        from: 0
                        to: 1
                        value: bridge.presetDownloadProgress >= 0 ? bridge.presetDownloadProgress : 0
                    }
                }
            }
        }
    }

    // ------------------------------------------------------------------ Dialogs (lazy-loaded on demand)
    Loader {
        id: saveProfileLoader
        active: false
        anchors.fill: parent
        sourceComponent: SaveProfileDialog {
            colMuted: win.colMuted
            onProfileSaved: (profileName) => {
                bridge.saveProfile(profileName, win.currentUiState());
                win.showToast("Saved profile \"" + profileName + "\"", false);
            }
            onClosed: Qt.callLater(() => { if (!opened) saveProfileLoader.active = false; })
        }
    }

    Loader {
        id: specsLoader
        active: false
        anchors.fill: parent
        sourceComponent: SpecsDialog {
            colMuted: win.colMuted
            colBorderSoft: win.colBorderSoft
            onClosed: Qt.callLater(() => { if (!opened) specsLoader.active = false; })
        }
    }

    Loader {
        id: settingsLoader
        active: false
        anchors.fill: parent
        sourceComponent: SettingsDialog {
            colBase: win.colBase
            colBorder: win.colBorder
            colBorderSoft: win.colBorderSoft
            colMuted: win.colMuted
            colAccent: win.colAccent
            uiRadius: win.uiRadius
            appBusy: win.busy
            onToastRequested: (msg, isErr) => win.showToast(msg, isErr)
            onOpenPresetLabRequested: win.openPresetLabDialog()
            onSaveSessionRequested: {
                if (bridge.hasDevice && bridge.restoreSession) {
                    bridge.saveSessionState(win.currentUiState());
                }
            }
            onClosed: Qt.callLater(() => { if (!opened) settingsLoader.active = false; })
        }
    }

    Loader {
        id: presetLabLoader
        active: false
        anchors.fill: parent
        sourceComponent: PresetLabDialog {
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
            onClosed: Qt.callLater(() => { if (!opened) presetLabLoader.active = false; })
        }
    }

    Loader {
        id: driverInstallLoader
        active: false
        anchors.fill: parent
        sourceComponent: DriverInstallDialog {
            colBase: win.colBase
            colBorder: win.colBorder
            colMuted: win.colMuted
            colAccent: win.colAccent
            uiRadius: win.uiRadius
            onClosed: Qt.callLater(() => { if (!opened) driverInstallLoader.active = false; })
        }
    }

    ColorDialog {
        id: picker
        title: "Brush colour"
        onAccepted: win.brush = win.hexOf(selectedColor)
    }

    Loader {
        id: requestSupportLoader
        active: false
        anchors.fill: parent
        sourceComponent: RequestSupportDialog {
            colText: win.colText
            colMuted: win.colMuted
            colBorderSoft: win.colBorderSoft
            onToastRequested: (msg, isErr) => win.showToast(msg, isErr)
            onOpenPresetLabRequested: win.openPresetLabDialog()
            onClosed: Qt.callLater(() => { if (!opened) requestSupportLoader.active = false; })
        }
    }
    ColorDialog {
        id: effectPicker
        title: win.lbActive ? "Light bar colour" : "Effect colour"
        onAccepted: {
            if (win.lbActive) {
                win.lbColorful = false;
                win.lbColor = win.hexOf(selectedColor);
            } else {
                win.colorful = false;
                win.effectColor = win.hexOf(selectedColor);
            }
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
    component HDivider: Rectangle {
        Layout.fillWidth: true; height: 1; color: win.colBorderSoft
    }
    component LevelSliderRow: RowLayout {
        id: levelRow
        property string label
        property int value
        property int maxValue: 5
        signal valuePicked(int newValue)
        Layout.fillWidth: true
        spacing: 10
        Label { text: levelRow.label; Layout.preferredWidth: 68 }
        Slider {
            Layout.fillWidth: true
            from: 0; to: levelRow.maxValue; stepSize: 1; snapMode: Slider.SnapAlways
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
