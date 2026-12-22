import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root
    title: "Request Keyboard Support"
    modal: true
    anchors.centerIn: parent
    width: Math.min((parent ? parent.width : 800) - 64, 540)
    leftPadding: 20; rightPadding: 20; topPadding: 8; bottomPadding: 16
    standardButtons: Dialog.Close

    property color colText: "#ffffff"
    property color colMuted: "#888888"
    property color colBorderSoft: "#333333"
    property var detectedList: []

    signal toastRequested(string message, bool isError)
    signal openPresetLabRequested()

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

    header: Label {
        text: root.title
        font.bold: true; font.pixelSize: 15
        leftPadding: 20; rightPadding: 20; topPadding: 16; bottomPadding: 6
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: root.colMuted
            font.pixelSize: 12
            text: "If your keyboard uses VIA or ByteTech HE (372e), it may only need a preset. For other protocols, copy the detected device summary below and open a Keyboard Support issue."
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 150
            radius: 6
            color: Qt.rgba(0, 0, 0, 0.22)
            border.color: root.colBorderSoft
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
                    color: root.colText
                    font.family: "monospace"
                    font.pixelSize: 11
                    text: root.buildIssueBody()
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
                    bridge.copyToClipboard(root.buildIssueBody());
                    root.toastRequested("Hardware info copied — paste into a Keyboard Support issue", false);
                }
            }
            Button {
                icon.name: "internet-web-browser"
                text: "Open GitHub Issue"
                onClicked: {
                    bridge.copyToClipboard(root.buildIssueBody());
                    bridge.openPath("https://github.com/hireri/linux-keyboards/issues/new/choose");
                }
            }
            Button {
                icon.name: "applications-graphics"
                icon.color: "transparent"
                text: "Open Preset Lab"
                onClicked: {
                    root.close();
                    root.openPresetLabRequested();
                }
            }
        }
    }
}
