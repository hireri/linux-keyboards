import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

ApplicationWindow {
    id: win
    width: 1140
    height: 620
    minimumWidth: 920
    minimumHeight: 540
    visible: true
    title: bridge.deviceName + " · Linux Keyboards"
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

    // Dynamic tabs derived from active device capabilities: each item is { key: "perkey"|"effects"|"keymap", title }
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
    property var currentEffectObj: ({ isOff: false, alwaysRainbow: false, usesSpeed: true, usesDirection: false, isReactive: false })
    readonly property bool fxIsOff: !!currentEffectObj.isOff
    readonly property bool fxAlwaysRainbow: !!currentEffectObj.alwaysRainbow
    readonly property bool fxIsRainbow: fxAlwaysRainbow || win.colorful
    readonly property bool fxUsesColor: !fxIsOff && !fxAlwaysRainbow
    readonly property bool fxUsesSpeed: !!currentEffectObj.usesSpeed
    readonly property bool fxUsesDirection: !!currentEffectObj.usesDirection
    readonly property bool fxIsReactive: !!currentEffectObj.isReactive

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

    property var keyLayout: []
    property var keyColors: startupColors
    property var keySlots: []
    property var keyLabels: []
    property var keyRects: []
    property var allKeycodes: []
    property int hoveredKey: -1

    function paint(i) { if (i >= 0 && keyColors[i] !== brush) bridge.setColor(i, brush); }
    function erase(i) { if (i >= 0 && keyColors[i] !== "#000000") bridge.setColor(i, "#000000"); }
    function syncEffectPreview() {
        bridge.setEffectPreview(win.effectId, win.effectColor, win.speed, win.direction, win.colorful);
    }
    function syncCurrentEffectObj() {
        for (var i = 0; i < effectsModel.count; i++) {
            var e = effectsModel.get(i);
            if (e.id === win.effectId) {
                win.currentEffectObj = {
                    isOff: e.isOff, alwaysRainbow: e.alwaysRainbow,
                    usesSpeed: e.usesSpeed, usesDirection: e.usesDirection, isReactive: e.isReactive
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
        if (bridge.hasKeymap) bridge.readKeymapLayer(win.currentLayer);
        syncEffectPreview();
    }

    onActiveModeChanged: {
        bridge.previewActive = (win.activeMode === "effects");
        if (win.activeMode === "effects") syncEffectPreview();
        if (win.activeMode === "keymap" && bridge.hasKeymap) bridge.readKeymapLayer(win.currentLayer);
    }
    onEffectIdChanged: { syncCurrentEffectObj(); syncEffectPreview(); }
    onEffectColorChanged: syncEffectPreview()
    onSpeedChanged: syncEffectPreview()
    onDirectionChanged: syncEffectPreview()
    onColorfulChanged: syncEffectPreview()

    ListModel { id: effectsModel }

    Timer { id: toastTimer; interval: 2800; onTriggered: win.toastText = "" }
    NumberAnimation { id: mixAnim; target: artKb; property: "mixT"; from: 0; to: 1; duration: 200; easing.type: Easing.OutCubic }

    Connections {
        target: bridge
        function onDeviceChanged() { win.reloadDeviceData(); }
        function onColorsReset(list) { win.keyColors = list; }
        function onColorChanged(index, hex) { var c = win.keyColors.slice(); c[index] = hex; win.keyColors = c; }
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
            if (op !== "probe" || !ok) showToast(msg, !ok);
        }
    }

    Component.onCompleted: {
        win.allKeycodes = bridge.commonKeycodes();
        reloadDeviceData();
        bridge.refresh();
    }

    // ------------------------------------------------------------------ 2-column layout
    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ============================================================ left control sidebar
        Rectangle {
            Layout.preferredWidth: 320
            Layout.minimumWidth: 320
            Layout.maximumWidth: 320
            Layout.fillHeight: true
            color: win.colSidebar

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                // ---- device identity + connection status
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.margins: 20
                    Layout.bottomMargin: 16
                    spacing: 14

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Label {
                            text: bridge.deviceName
                            font.pixelSize: 18
                            font.bold: true
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }

                        RowLayout {
                            spacing: 6
                            Rectangle {
                                width: 8; height: 8; radius: 4
                                color: win.busy ? "#ffcc00"
                                     : win.transport === "wired" ? "#34c759"
                                     : win.transport === "dongle" ? "#0a84ff" : "#ff453a"
                            }
                            Label {
                                text: win.busy ? "Working…"
                                    : win.transport === "wired" ? "USB"
                                    : win.transport === "dongle" ? ("2.4 GHz" + (win.battery >= 0 ? " · " + win.battery + "%" : ""))
                                    : "Offline"
                                color: win.colMuted
                                font.pixelSize: 12
                            }
                            ToolButton {
                                visible: bridge.hasBattery
                                text: "⟳"
                                implicitWidth: 24; implicitHeight: 24
                                padding: 0
                                ToolTip.visible: hovered
                                ToolTip.text: "Refresh battery"
                                onClicked: bridge.readBattery()
                            }
                        }
                    }

                    // Dynamic native Darkly mode switcher
                    TabBar {
                        id: modeTabs
                        Layout.fillWidth: true
                        implicitWidth: 0
                        visible: win.availableTabs.length > 1
                        currentIndex: win.tab
                        onCurrentIndexChanged: if (win.tab !== currentIndex) win.tab = currentIndex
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
                    Layout.margins: 20

                    // ---- Mode: Per-key
                    ColumnLayout {
                        anchors.fill: parent
                        visible: win.activeMode === "perkey"
                        spacing: 14

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 6
                            columnSpacing: 10
                            rowSpacing: 10
                            Repeater {
                                model: win.swatches
                                delegate: Item {
                                    Layout.fillWidth: true
                                    implicitHeight: 34
                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 32; height: 32; radius: 16
                                        color: modelData
                                        readonly property bool selected: win.brush.toLowerCase() === modelData.toLowerCase()
                                        border.width: selected ? 3 : 1
                                        border.color: selected ? win.colAccent : win.colBorder
                                        Behavior on border.width { NumberAnimation { duration: 100 } }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: win.brush = modelData
                                        }
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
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
                            Button {
                                text: "Pick…"
                                onClicked: { picker.selectedColor = win.brush; picker.open() }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Button {
                                Layout.fillWidth: true
                                text: "Fill all"
                                onClicked: bridge.fillAll(win.brush)
                            }
                            Button {
                                Layout.fillWidth: true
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
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true

                            Flow {
                                width: parent.availableWidth
                                spacing: 6
                                Repeater {
                                    model: win.allKeycodes
                                    delegate: Button {
                                        visible: win.keycodeFilter.length === 0 || modelData.label.toLowerCase().indexOf(win.keycodeFilter) >= 0
                                        text: modelData.label
                                        enabled: win.selectedKeyIndex >= 0 && !win.busy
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
                    Layout.margins: 20
                    Layout.topMargin: 14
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
                        enabled: !win.busy && !(win.activeMode === "effects" && win.transport === "dongle")
                        contentItem: Label {
                            text: (win.activeMode === "effects" && win.transport === "dongle") ? "USB cable required" : "Apply"
                            color: parent.enabled ? win.colOnAccent : win.colMuted
                            font.bold: true
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        onClicked: {
                            if (win.activeMode === "perkey") bridge.applyPerKey(win.brightness);
                            else bridge.applyEffect(win.effectId, win.effectColor, win.brightness, win.speed, win.direction, win.colorful);
                        }
                    }

                    Button {
                        Layout.fillWidth: true
                        visible: win.activeMode === "perkey" && bridge.hasReadBack
                        text: "Read from keyboard"
                        enabled: !win.busy && win.transport !== "dongle"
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

            // High-fidelity art-pack renderer (when an art pack is installed/bundled)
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
                rects: win.keyRects
                slots: win.keySlots
                brightness: win.brightness
                previewMode: win.activeMode === "effects"
                mixT: 1.0
                lutSource: "image://galaxy70/lut?v=" + bridge.lutVersion
                lutPrevSource: "image://galaxy70/lutprev?v=" + bridge.lutPrevVersion
                previewLutSource: "image://galaxy70/preview?v=" + bridge.previewLutVersion
                lightmapSource: "image://galaxy70/lightmap?v=" + bridge.lutVersion
                lightmapPrevSource: "image://galaxy70/lightmapprev?v=" + bridge.lutPrevVersion
                previewLightmapSource: "image://galaxy70/previewlightmap?v=" + bridge.previewLutVersion
                onPaintRequested: (index) => win.paint(index)
                onEraseRequested: (index) => win.erase(index)
                onKeyTriggered: (index) => bridge.triggerPreviewKey(index)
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
                onPaintRequested: (index) => win.paint(index)
                onEraseRequested: (index) => win.erase(index)
                onKeyTriggered: (index) => bridge.triggerPreviewKey(index)
                onKeySelected: (index) => win.selectedKeyIndex = index
                onHoverIndexChanged: if (visible) win.hoveredKey = hoverIndex
            }

            // Quiet hover readout / transient toast below the keyboard (no box/border; keeps text during fade-out)
            RowLayout {
                id: stageReadout
                readonly property bool showToastNow: win.toastText.length > 0
                readonly property bool showHoverNow: !showToastNow && win.activeMode === "perkey" && win.hoveredKey >= 0
                readonly property bool showReactiveNow: !showToastNow && win.activeMode === "effects" && win.fxIsReactive
                readonly property bool showKeymapNow: !showToastNow && win.activeMode === "keymap" && win.selectedKeyIndex >= 0
                readonly property bool active: showToastNow || showHoverNow || showReactiveNow || showKeymapNow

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
