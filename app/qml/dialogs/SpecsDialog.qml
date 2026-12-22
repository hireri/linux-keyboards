import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root
    title: bridge.deviceName + " — Specifications"
    modal: true
    anchors.centerIn: parent
    width: Math.min((parent ? parent.width : 800) - 80, 520)
    height: Math.min((parent ? parent.height : 600) - 80, Math.max(300, specsList.length * 40 + 132))
    leftPadding: 20; rightPadding: 20; topPadding: 8; bottomPadding: 16
    standardButtons: Dialog.Close

    property color colMuted: "#888888"
    property color colBorderSoft: "#333333"
    property var specsList: []

    function openSpecs() {
        specsList = bridge.deviceSpecs();
        open();
    }

    header: Label {
        text: root.title
        font.bold: true; font.pixelSize: 15
        leftPadding: 20; rightPadding: 20; topPadding: 16; bottomPadding: 6
    }

    ListView {
        id: specsView
        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: root.specsList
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
                    color: root.colMuted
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
                color: root.colBorderSoft
                visible: index < root.specsList.length - 1
            }
        }
    }
}
