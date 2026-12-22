import QtQuick
import QtQuick.Window

// The keyboard rendered from the art textures (base + per-key LUT + blurred lightmap + glow + normal),
// as one ShaderEffect quad. Mouse hit-testing uses the key rectangles from the art.
Item {
    id: root

    property var rects: []               // per key index: [x, y, w, h] normalised to the art
    property var slots: []               // per key index: LED slot (for the hover highlight)
    property int hoverIndex: -1
    property real mixT: 1.0              // colour transition progress (0..1)
    property bool previewMode: false     // true = live effect preview, false = per-key painter
    property bool keymapMode: false
    property bool eyedropperMode: false
    property string lutSource: ""
    property string lutPrevSource: ""
    property string previewLutSource: ""
    property string lightmapSource: ""
    property string lightmapPrevSource: ""
    property string previewLightmapSource: ""
    property string baseSource: ""
    property string slotSource: ""
    property string glowSource: ""
    property string normalSource: ""
    property int brightness: 5           // 0..5
    property real artW: 1596
    property real artH: 640
    property int artVersion: 0
    onArtVersionChanged: {
        imgBase.source = ""; imgBase.source = root.baseSource;
        imgSlot.source = ""; imgSlot.source = root.slotSource;
        imgGlow.source = ""; imgGlow.source = root.glowSource;
        imgNormal.source = ""; imgNormal.source = root.normalSource;
    }
    implicitWidth: 0
    implicitHeight: 0

    signal strokeStarted()
    signal paintRequested(int index)
    signal eraseRequested(int index)
    signal eyedropRequested(int index)
    signal keyTriggered(int index)
    signal keySelected(int index)

    property real maxScale: 1.0 / Math.max(1.0, Screen.devicePixelRatio || 1.0)
    property real scale: Math.min(maxScale, width / artW, height / artH)
    property real shownW: artW * scale
    property real shownH: artH * scale

    function indexAt(px, py) {
        const ox = (width - shownW) / 2, oy = (height - shownH) / 2;
        const nx = (px - ox) / shownW, ny = (py - oy) / shownH;
        if (nx < 0 || ny < 0 || nx > 1 || ny > 1) return -1;
        for (let i = 0; i < rects.length; i++) {
            const r = rects[i];
            if (nx >= r[0] && nx <= r[0] + r[2] && ny >= r[1] && ny <= r[1] + r[3]) return i;
        }
        return -1;
    }

    Image { id: imgBase; source: root.baseSource; cache: false; visible: false }
    Image { id: imgSlot; source: root.slotSource; cache: false; visible: false }
    Image { id: imgGlow; source: root.glowSource; cache: false; visible: false }
    Image { id: imgNormal; source: root.normalSource; cache: false; visible: false }
    Image { id: imgLut; source: root.previewMode ? root.previewLutSource : root.lutSource; asynchronous: false; cache: false; visible: false }
    Image { id: imgLutPrev; source: root.previewMode ? root.previewLutSource : root.lutPrevSource; asynchronous: false; cache: false; visible: false }
    Image { id: imgLightmap; source: root.previewMode ? root.previewLightmapSource : root.lightmapSource; smooth: true; asynchronous: false; cache: false; visible: false }
    Image { id: imgLightmapPrev; source: root.previewMode ? root.previewLightmapSource : root.lightmapPrevSource; smooth: true; asynchronous: false; cache: false; visible: false }

    ShaderEffect {
        id: fx
        x: (root.width - root.shownW) / 2
        y: (root.height - root.shownH) / 2
        width: root.shownW
        height: root.shownH
        property variant baseTex: imgBase
        property variant slotTex: imgSlot
        property variant lightmapTex: imgLightmap
        property variant lightmapPrevTex: imgLightmapPrev
        property variant glowTex: imgGlow
        property variant normalTex: imgNormal
        property variant lutTex: imgLut
        property variant lutPrevTex: imgLutPrev
        property real mixT: root.previewMode ? 1.0 : root.mixT
        property real brightnessL: root.brightness / 5.0
        property real hoverSlot: root.hoverIndex >= 0 ? (root.slots[root.hoverIndex] || 0) : 0
        property size texSize: Qt.size(root.artW, root.artH)
        fragmentShader: "qrc:/shaders/art.frag.qsb"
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
