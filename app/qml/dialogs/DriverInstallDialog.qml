import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root
    title: "Install Driver"
    modal: true
    anchors.centerIn: parent
    width: Math.min((parent ? parent.width : 800) - 64, 420)
    leftPadding: 20; rightPadding: 20; topPadding: 8; bottomPadding: 18
    closePolicy: bridge.driverInstalling ? Popup.NoAutoClose : (Popup.CloseOnEscape | Popup.CloseOnPressOutside)

    property color colBase: "#222222"
    property color colBorder: "#444444"
    property color colMuted: "#888888"
    property color colAccent: "#0a84ff"
    property real uiRadius: 8

    property string driverBackend: ""
    property string boardName: ""
    property string deviceId: ""
    property string sha256: ""
    property int sizeBytes: 0
    property string previewImageUrl: ""
    property bool installAccepted: false
    property bool shaCopied: false

    header: Label {
        text: root.title
        font.bold: true; font.pixelSize: 15
        leftPadding: 20; rightPadding: 20; topPadding: 16; bottomPadding: 6
    }

    Timer {
        id: shaCopiedTimer
        interval: 1600
        onTriggered: root.shaCopied = false
    }

    onClosed: {
        if (!installAccepted && driverBackend.length > 0 && !bridge.driverInstalling) {
            bridge.dismissDriverInstall(driverBackend);
        }
        installAccepted = false;
        shaCopied = false;
    }

    Connections {
        target: bridge
        function onDriverInstallPrompt(backend, boardName, deviceId, sha256, sizeBytes, previewImageUrl) {
            root.driverBackend = backend;
            root.boardName = boardName;
            root.deviceId = deviceId;
            root.sha256 = sha256;
            root.sizeBytes = sizeBytes;
            root.previewImageUrl = previewImageUrl || "";
            root.installAccepted = false;
            root.shaCopied = false;
            if (!root.opened) root.open();
        }
    }

    ColumnLayout {
        width: parent.width
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 14

            Rectangle {
                Layout.preferredWidth: 108
                Layout.preferredHeight: 54
                radius: Math.min(8, root.uiRadius)
                color: root.colBase
                border.color: root.colBorder
                border.width: 1
                clip: true

                Image {
                    id: driverPreviewImg
                    anchors.fill: parent
                    anchors.margins: 4
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    source: root.previewImageUrl
                }

                BusyIndicator {
                    anchors.centerIn: parent
                    implicitWidth: 20
                    implicitHeight: 20
                    running: visible
                    visible: root.previewImageUrl.length > 0 && driverPreviewImg.status === Image.Loading
                }

                Label {
                    anchors.centerIn: parent
                    text: "No image"
                    font.pixelSize: 11
                    color: root.colMuted
                    visible: root.previewImageUrl.length === 0 || driverPreviewImg.status === Image.Error
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                spacing: 4

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Label {
                        text: root.boardName
                        font.pixelSize: 15
                        font.bold: true
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Label {
                        text: root.deviceId.replace("_", ":")
                        font.family: "monospace"
                        font.pixelSize: 11
                        color: root.colMuted
                    }
                }

                Label {
                    Layout.fillWidth: true
                    font.pixelSize: 12
                    color: root.colMuted
                    elide: Text.ElideRight
                    text: "lk-driver-" + root.driverBackend + " · "
                        + Math.max(1, Math.round(root.sizeBytes / 1024)) + " KB"
                }
            }
        }

        Label {
            Layout.fillWidth: true
            font.family: "monospace"
            font.pixelSize: 10
            color: root.shaCopied ? root.colAccent : root.colMuted
            elide: Text.ElideMiddle
            text: root.shaCopied
                ? "SHA-256 copied to clipboard"
                : ("SHA-256: " + root.sha256)

            ToolTip.visible: shaMouse.containsMouse
            ToolTip.text: "Click to copy SHA-256"

            MouseArea {
                id: shaMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    bridge.copyToClipboard(root.sha256);
                    root.shaCopied = true;
                    shaCopiedTimer.restart();
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            visible: !bridge.driverInstalling && bridge.driverInstallError.length > 0
            implicitHeight: errLbl.implicitHeight + 14
            radius: Math.min(6, root.uiRadius)
            color: Qt.rgba(1.0, 0.27, 0.23, 0.12)
            border.color: Qt.rgba(1.0, 0.27, 0.23, 0.45)
            border.width: 1

            Label {
                id: errLbl
                anchors.fill: parent
                anchors.margins: 7
                wrapMode: Text.WordWrap
                font.pixelSize: 12
                color: "#ff453a"
                text: bridge.driverInstallError
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 2
            visible: bridge.driverInstalling
            spacing: 8

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                ProgressBar {
                    Layout.fillWidth: true
                    indeterminate: bridge.busyProgress < 0
                    from: 0
                    to: 1
                    value: bridge.busyProgress >= 0 ? bridge.busyProgress : 0
                }

                Label {
                    Layout.fillWidth: true
                    font.pixelSize: 11
                    color: root.colMuted
                    elide: Text.ElideRight
                    text: bridge.busyMessage.length > 0 ? bridge.busyMessage : "Downloading…"
                }
            }

            ToolButton {
                icon.name: "window-close"
                icon.width: 16; icon.height: 16
                implicitWidth: 30; implicitHeight: 30
                topInset: 0; bottomInset: 0; leftInset: 0; rightInset: 0
                topPadding: 4; bottomPadding: 4; leftPadding: 4; rightPadding: 4
                ToolTip.visible: hovered
                ToolTip.text: "Cancel download"
                Accessible.name: "Cancel download"
                onClicked: {
                    root.installAccepted = false;
                    bridge.cancelDriverInstall();
                    root.close();
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 2
            visible: !bridge.driverInstalling
            spacing: 8

            Item { Layout.fillWidth: true }

            Button {
                text: "Not now"
                onClicked: {
                    root.installAccepted = false;
                    root.close();
                }
            }

            Button {
                highlighted: true
                icon.name: "download"
                text: bridge.driverInstallError.length > 0 ? "Retry" : "Install"
                onClicked: {
                    root.installAccepted = true;
                    bridge.approveDriverInstall(root.driverBackend);
                }
            }
        }
    }
}
