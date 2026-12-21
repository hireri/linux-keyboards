import QtQuick
import QtQuick.Controls

// Generic vector fallback keyboard rendered directly from layout geometry (KLE / KeySpec).
// Used whenever a connected keyboard does not have an installed photo/art pack.
Item {
    id: root

    property var layout: []            // [{label, slot, row, col, x, y, w, h}]
    property var colors: []            // per-key hex strings (active per-key or preview colours)
    property var keymapLabels: []      // optional VIA layer keycode labels (shown in keymapMode)
    property int hoverIndex: -1
    property int selectedIndex: -1
    property int brightness: 5
    property bool previewMode: false
    property bool keymapMode: false
    property bool eyedropperMode: false

    signal strokeStarted()
    signal paintRequested(int index)
    signal eraseRequested(int index)
    signal eyedropRequested(int index)
    signal keyTriggered(int index)
    signal keySelected(int index)

    readonly property color colCase: Qt.rgba(palette.base.r, palette.base.g, palette.base.b, 0.92)
    readonly property color colCap: palette.button
    readonly property color colText: palette.windowText
    readonly property color colAccent: palette.highlight
    readonly property color colBorder: Qt.rgba(colText.r, colText.g, colText.b, 0.16)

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
    readonly property real unit: Math.max(16, Math.min(width / (maxX + padU * 2), height / (maxY + padU * 2)))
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
        radius: Math.max(10, root.unit * 0.28)
        color: root.colCase
        border.color: root.colBorder
        border.width: 1

        // Recessed switch plate
        Rectangle {
            anchors.fill: parent
            anchors.margins: root.unit * 0.24
            radius: Math.max(6, root.unit * 0.14)
            color: Qt.darker(root.colCase, 1.35)
        }

        Repeater {
            model: root.layout
            delegate: Item {
                readonly property var k: modelData
                readonly property string kHex: (index < root.colors.length && root.colors[index]) ? root.colors[index] : "#000000"
                readonly property bool lit: !root.keymapMode && root.isLit(kHex) && root.brightF > 0
                readonly property bool hovered: root.hoverIndex === index
                readonly property bool selected: root.keymapMode && root.selectedIndex === index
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
                    radius: Math.max(4, root.unit * 0.13)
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
                        radius: Math.max(3, root.unit * 0.09)
                        color: lit ? Qt.tint(Qt.lighter(root.colCap, 1.06), Qt.rgba(Qt.color(kHex).r, Qt.color(kHex).g, Qt.color(kHex).b, 0.16 * root.brightF))
                             : Qt.lighter(root.colCap, 1.06)
                    }

                    Label {
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: -Math.max(1, root.unit * 0.03)
                        width: parent.width - 6
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        font.pixelSize: Math.max(9, Math.min(13, root.unit * 0.23))
                        font.bold: selected
                        color: root.colText
                        text: (root.keymapMode && index < root.keymapLabels.length && root.keymapLabels[index])
                              ? root.keymapLabels[index] : (k.label || "")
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
            if (root.keymapMode) {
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
            if (!root.keymapMode && !root.previewMode && !root.eyedropperMode && !(m.modifiers & Qt.AltModifier) && pressed && i >= 0) {
                if (m.buttons & Qt.LeftButton) root.paintRequested(i);
                else if (m.buttons & Qt.RightButton) root.eraseRequested(i);
            }
        }
        onExited: root.hoverIndex = -1
    }
}
