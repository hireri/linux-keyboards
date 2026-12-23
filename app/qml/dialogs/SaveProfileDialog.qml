import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root
    title: "Save Lighting Profile"
    modal: true
    anchors.centerIn: parent
    width: 340
    leftPadding: 20; rightPadding: 20; topPadding: 8; bottomPadding: 16
    standardButtons: Dialog.Ok | Dialog.Cancel

    property color colMuted: "#888888"
    signal profileSaved(string profileName)

    header: Label {
        text: root.title
        font.bold: true; font.pixelSize: 15
        leftPadding: 20; rightPadding: 20; topPadding: 16; bottomPadding: 6
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10
        Label {
            text: "Profile name"
            color: root.colMuted
        }
        TextField {
            id: profileNameInput
            Layout.fillWidth: true
            placeholderText: "e.g. Coding, Gaming, Night…"
            onAccepted: root.accept()
        }
    }

    onOpened: {
        profileNameInput.text = "";
        profileNameInput.forceActiveFocus();
    }
    onAccepted: {
        const profileName = profileNameInput.text.trim();
        if (profileName.length > 0) {
            root.profileSaved(profileName);
        }
    }
}
