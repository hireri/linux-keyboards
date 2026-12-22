import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    spacing: 12

    property int currentLayer: 0
    property string keycodeFilter: ""
    property var allKeycodes: []
    property int selectedKeyIndex: -1
    property bool appBusy: false

    signal layerChangedByUser(int layerIndex)
    signal filterChangedByUser(string filterText)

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
            currentIndex: root.currentLayer
            onActivated: (layerIndex) => {
                root.layerChangedByUser(layerIndex);
                bridge.readKeymapLayer(layerIndex);
            }
        }
    }

    TextField {
        Layout.fillWidth: true
        placeholderText: "Filter keycodes…"
        text: root.keycodeFilter
        onTextChanged: root.filterChangedByUser(text.toLowerCase())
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
                model: root.allKeycodes
                delegate: Button {
                    visible: root.keycodeFilter.length === 0 || modelData.label.toLowerCase().indexOf(root.keycodeFilter) >= 0
                    text: modelData.label
                    enabled: root.selectedKeyIndex >= 0 && !root.appBusy && !bridge.isOfflinePreview
                    implicitHeight: 30
                    onClicked: bridge.setKeycode(root.currentLayer, root.selectedKeyIndex, modelData.code)
                }
            }
        }
    }
}
