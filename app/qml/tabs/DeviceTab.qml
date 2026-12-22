import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    property color colMuted: "#888888"
    property color colBorderSoft: "#333333"
    property var keyLabels: []
    property int socdKeyA: -1
    property int socdKeyB: -1
    property int socdMode: 1
    property var socdModeOptions: []
    property var socdModeNames: []

    signal socdKeyAPicked(int keyIndex)
    signal socdKeyBPicked(int keyIndex)
    signal socdModePicked(int modeIndex)
    signal toastRequested(string message, bool isError)

    component HDivider: Rectangle {
        Layout.fillWidth: true; height: 1; color: root.colBorderSoft
    }

    ColumnLayout {
        width: parent.width
        spacing: 12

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
                        const indexA = root.keyLabels.indexOf("A");
                        const indexD = root.keyLabels.indexOf("D");
                        if (indexA >= 0 && indexD >= 0) {
                            bridge.addSocdPair(indexA, indexD, root.socdMode);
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
                    model: root.keyLabels
                    currentIndex: root.socdKeyA >= 0 ? root.socdKeyA : Math.max(0, root.keyLabels.indexOf("A"))
                    onActivated: (keyIndex) => root.socdKeyAPicked(keyIndex)
                }
                Label { text: "+"; color: root.colMuted }
                ComboBox {
                    id: socdComboB
                    Layout.fillWidth: true
                    model: root.keyLabels
                    currentIndex: root.socdKeyB >= 0 ? root.socdKeyB : Math.max(0, root.keyLabels.indexOf("D"))
                    onActivated: (keyIndex) => root.socdKeyBPicked(keyIndex)
                }
            }

            ComboBox {
                Layout.fillWidth: true
                model: root.socdModeOptions
                currentIndex: root.socdMode
                onActivated: (modeIndex) => root.socdModePicked(modeIndex)
            }

            Button {
                Layout.fillWidth: true
                highlighted: true
                text: "Add SOCD Pair"
                onClicked: {
                    const keyA = socdComboA.currentIndex;
                    const keyB = socdComboB.currentIndex;
                    if (keyA >= 0 && keyB >= 0 && keyA !== keyB) {
                        bridge.addSocdPair(keyA, keyB, root.socdMode);
                    } else {
                        root.toastRequested("Pick two different keys", true);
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
                        text: (root.keyLabels[modelData.keyA] || "?") + " + " + (root.keyLabels[modelData.keyB] || "?")
                              + " · " + (root.socdModeNames[modelData.mode] || ("Mode " + modelData.mode))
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
