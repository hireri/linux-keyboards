import QtQuick
import QtQuick.Controls

// Generic vector fallback keyboard rendered directly from layout geometry (KLE / KeySpec).
// Used whenever a connected keyboard does not have an installed photo/art pack.
Item {
    id: root

    property var layout: []            // [{label, slot, row, col, x, y, w, h}]
    property var colors: []            // per-key hex strings (active per-key or preview colours)
    property var keymapLabels: []      // optional VIA layer keycode labels (shown in keymapMode)
    property var actuationData: []     // optional HE per-key {actuationMm, rapidTrigger, ...}
    property var liveTravel: []        // optional HE per-key live depth in mm
    property double maxTravelMm: 3.4
    property var selectedIndices: []   // multi-key selection for actuation mode
    property int hoverIndex: -1
    property int selectedIndex: -1
    property int brightness: 5
    property bool previewMode: false
    property bool keymapMode: false
    property bool actuationMode: false
    property bool eyedropperMode: false

    signal strokeStarted()
    signal paintRequested(int index)
    signal eraseRequested(int index)
    signal eyedropRequested(int index)
    signal keyTriggered(int index)
    signal keySelected(int index)
    signal keyToggled(int index, bool additive)

    readonly property color colCase: Qt.rgba(theme.colBase.r, theme.colBase.g, theme.colBase.b, 0.94)
    readonly property color colCap: theme.colButton
    readonly property color colText: theme.colText
    readonly property color colAccent: theme.colAccent
    readonly property color colBorder: theme.colBorder
    readonly property bool classicBevel: theme.classicBevel

    // Compute layout bounds in keycap units
    readonly property real maxX: {
        var m = 1.0;
        for (var i = 0; i < layout.length; i++) m = Math.max(m, layout[i].x + layout[i].w);
        return m;
    }
    readonly property real maxY: {
        var m = 1.0;
        for (var i = 0; i < layout.length; i++) m = Math.max(m, layout[i].y + (layout[i].h || 1.0));
        return m;
    }

    readonly property real padU: 0.42
    readonly property real unit: Math.max(16, Math.min(64, width / (maxX + padU * 2), height / (maxY + padU * 2)))
    readonly property real boardW: (maxX + padU * 2) * unit
    readonly property real boardH: (maxY + padU * 2) * unit
    readonly property real brightF: brightness / 5.0

    function indexAt(px, py) {
        const bx = (width - boardW) / 2 + padU * unit;
        const by = (height - boardH) / 2 + padU * unit;
        const ux = (px - bx) / unit;
        const uy = (py - by) / unit;
        for (var i = 0; i < layout.length; i++) {
            const k = layout[i];
            const kh = k.h || 1.0;
            if (ux >= k.x && ux <= k.x + k.w && uy >= k.y && uy <= k.y + kh) return i;
        }
        return -1;
    }

    function isLit(hex) {
        return hex && hex !== "#000000" && hex !== "#000";
    }

    // Keyboard chassis
    Rectangle {
        id: chassis
        x: (root.width - root.boardW) / 2
        y: (root.height - root.boardH) / 2
        width: root.boardW
        height: root.boardH
        radius: root.classicBevel ? 0 : Math.max(10, root.unit * 0.28)
        color: root.colCase
        border.color: root.colBorder
        border.width: 1

        // Recessed switch plate
        Rectangle {
            anchors.fill: parent
            anchors.margins: root.unit * 0.24
            radius: root.classicBevel ? 0 : Math.max(6, root.unit * 0.14)
            color: Qt.darker(root.colCase, 1.35)
        }

        Repeater {
            model: root.layout
            delegate: Item {
                readonly property var k: modelData
                readonly property string kHex: (index < root.colors.length && root.colors[index]) ? root.colors[index] : "#000000"
                readonly property bool lit: !root.keymapMode && !root.actuationMode && root.isLit(kHex) && root.brightF > 0
                readonly property bool hovered: root.hoverIndex === index
                readonly property bool selected: (root.keymapMode && root.selectedIndex === index)
                                              || (root.actuationMode && root.selectedIndices.indexOf(index) >= 0)
                readonly property var actInfo: (root.actuationMode && index < root.actuationData.length) ? root.actuationData[index] : null
                readonly property bool hasRt: !!(actInfo && actInfo.rapidTrigger)
                readonly property real travelFrac: (root.actuationMode && index < root.liveTravel.length && root.maxTravelMm > 0)
                                                 ? Math.max(0, Math.min(1, root.liveTravel[index] / root.maxTravelMm)) : 0.0
                readonly property real gap: Math.max(2, root.unit * 0.06)

                x: (root.padU + k.x) * root.unit + gap * 0.5
                y: (root.padU + k.y) * root.unit + gap * 0.5
                width: k.w * root.unit - gap
                height: (k.h || 1.0) * root.unit - gap

                // Soft under-keycap glow halo
                Rectangle {
                    visible: lit
                    anchors.fill: parent
                    anchors.margins: -Math.max(2, root.unit * 0.07)
                    radius: Math.max(5, root.unit * 0.16)
                    color: kHex
                    opacity: 0.36 * root.brightF
                }

                // Keycap outer body
                Rectangle {
                    anchors.fill: parent
                    radius: root.classicBevel ? 0 : Math.max(4, root.unit * 0.13)
                    color: selected ? Qt.tint(root.colCap, Qt.rgba(root.colAccent.r, root.colAccent.g, root.colAccent.b, 0.28))
                         : hovered ? Qt.lighter(root.colCap, 1.14) : root.colCap
                    border.width: selected ? 2 : 1
                    border.color: selected ? root.colAccent
                                : lit ? Qt.rgba(Qt.color(kHex).r, Qt.color(kHex).g, Qt.color(kHex).b, 0.72 * root.brightF + 0.18)
                                : root.colBorder

                    // Subtle top-face bevel
                    Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: Math.max(2, root.unit * 0.07)
                        anchors.rightMargin: Math.max(2, root.unit * 0.07)
                        anchors.topMargin: Math.max(2, root.unit * 0.05)
                        anchors.bottomMargin: Math.max(3, root.unit * 0.11)
                        radius: root.classicBevel ? 0 : Math.max(3, root.unit * 0.09)
                        color: lit ? Qt.tint(Qt.lighter(root.colCap, 1.06), Qt.rgba(Qt.color(kHex).r, Qt.color(kHex).g, Qt.color(kHex).b, 0.16 * root.brightF))
                             : Qt.lighter(root.colCap, 1.06)

                        // Live Hall travel fill bar (bottom-up)
                        Rectangle {
                            visible: root.actuationMode && travelFrac > 0.01
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: Math.max(2, parent.height * travelFrac)
                            radius: parent.radius
                            color: hasRt ? Qt.rgba(1.0, 0.58, 0.0, 0.42) : Qt.rgba(root.colAccent.r, root.colAccent.g, root.colAccent.b, 0.42)
                        }
                    }

                    // Rapid Trigger indicator dot (top-right corner)
                    Rectangle {
                        visible: root.actuationMode && hasRt
                        width: Math.max(5, root.unit * 0.12)
                        height: width
                        radius: width * 0.5
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.topMargin: Math.max(3, root.unit * 0.08)
                        anchors.rightMargin: Math.max(3, root.unit * 0.08)
                        color: "#ff9500"
                    }

                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.verticalCenterOffset: root.actuationMode ? -Math.max(4, root.unit * 0.10) : -Math.max(1, root.unit * 0.03)
                        width: parent.width - 6
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        font.pixelSize: Math.max(9, Math.min(13, root.unit * 0.23))
                        font.bold: selected
                        color: root.colText
                        text: (root.keymapMode && index < root.keymapLabels.length && root.keymapLabels[index])
                              ? root.keymapLabels[index] : (k.label || "")
                    }

                    // Per-key actuation mm readout in actuation mode
                    Label {
                        visible: root.actuationMode && actInfo !== null
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: Math.max(2, root.unit * 0.07)
                        font.pixelSize: Math.max(8, Math.min(10, root.unit * 0.17))
                        color: hasRt ? "#ff9500" : Qt.rgba(root.colText.r, root.colText.g, root.colText.b, 0.65)
                        text: actInfo ? Number(actInfo.actuationMm).toFixed(1) : ""
                    }
                }
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: root.hoverIndex >= 0
                   ? (root.eyedropperMode ? Qt.CrossCursor : Qt.PointingHandCursor)
                   : Qt.ArrowCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: (m) => {
            const i = root.indexAt(m.x, m.y);
            if (i < 0) return;
            if (root.actuationMode) {
                if (m.button === Qt.LeftButton) {
                    const add = !!(m.modifiers & (Qt.ControlModifier | Qt.ShiftModifier));
                    root.keyToggled(i, add);
                }
            } else if (root.keymapMode) {
                if (m.button === Qt.LeftButton) root.keySelected(i);
            } else if (root.previewMode) {
                if (m.button === Qt.LeftButton) root.keyTriggered(i);
            } else if (m.button === Qt.LeftButton && (root.eyedropperMode || (m.modifiers & Qt.AltModifier))) {
                root.eyedropRequested(i);
            } else {
                root.strokeStarted();
                if (m.button === Qt.RightButton) root.eraseRequested(i);
                else root.paintRequested(i);
            }
        }
        onPositionChanged: (m) => {
            const i = root.indexAt(m.x, m.y);
            if (i !== root.hoverIndex) root.hoverIndex = i;
            if (!root.actuationMode && !root.keymapMode && !root.previewMode && !root.eyedropperMode && !(m.modifiers & Qt.AltModifier) && pressed && i >= 0) {
                if (m.buttons & Qt.LeftButton) root.paintRequested(i);
                else if (m.buttons & Qt.RightButton) root.eraseRequested(i);
            }
        }
        onExited: root.hoverIndex = -1
    }
}
