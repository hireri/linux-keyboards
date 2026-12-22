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
        const originX = (width - shownW) / 2, originY = (height - shownH) / 2;
        const normX = (px - originX) / shownW, normY = (py - originY) / shownH;
        if (normX < 0 || normY < 0 || normX > 1 || normY > 1) return -1;
        for (let i = 0; i < rects.length; i++) {
            const rect = rects[i];
            if (normX >= rect[0] && normX <= rect[0] + rect[2]
                    && normY >= rect[1] && normY <= rect[1] + rect[3]) {
                return i;
            }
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
            const keyIndex = root.indexAt(m.x, m.y);
            if (keyIndex < 0) return;
            const isLeftButton = m.button === Qt.LeftButton;
            if (root.keymapMode) {
                if (isLeftButton) root.keySelected(keyIndex);
            } else if (root.previewMode) {
                if (isLeftButton) root.keyTriggered(keyIndex);
            } else if (isLeftButton && (root.eyedropperMode || (m.modifiers & Qt.AltModifier))) {
                root.eyedropRequested(keyIndex);
            } else {
                root.strokeStarted();
                if (m.button === Qt.RightButton) root.eraseRequested(keyIndex);
                else root.paintRequested(keyIndex);
            }
        }
        onPositionChanged: (m) => {
            const keyIndex = root.indexAt(m.x, m.y);
            if (keyIndex !== root.hoverIndex) root.hoverIndex = keyIndex;
            const isPainting = !root.keymapMode && !root.previewMode && !root.eyedropperMode
                && !(m.modifiers & Qt.AltModifier) && pressed && keyIndex >= 0;
            if (isPainting) {
                if (m.buttons & Qt.LeftButton) root.paintRequested(keyIndex);
                else if (m.buttons & Qt.RightButton) root.eraseRequested(keyIndex);
            }
        }
        onExited: root.hoverIndex = -1
    }
}
