import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    property color colMuted: "#888888"
    property color colBorderSoft: "#333333"
    property bool appBusy: false

    property var selectedActKeys: []
    property real actPointMm: 2.0
    property bool rtEnabled: false
    property real rtPressMm: 0.30
    property real rtReleaseMm: 0.30
    property bool dzEnabled: true
    property real dzTopMm: 0.10
    property real dzBottomMm: 0.10

    signal selectKeysByLabelsRequested(var labels)
    signal clearSelectionRequested()
    signal actPointMmChangedByUser(real mm)
    signal rtEnabledChangedByUser(bool enabled)
    signal rtPressMmChangedByUser(real mm)
    signal rtReleaseMmChangedByUser(real mm)
    signal dzEnabledChangedByUser(bool enabled)
    signal dzTopMmChangedByUser(real mm)
    signal dzBottomMmChangedByUser(real mm)

    component HDivider: Rectangle {
        Layout.fillWidth: true; height: 1; color: root.colBorderSoft
    }

    component MillimetreSlider: ColumnLayout {
        id: mmSlider
        property string title
        property real value
        property real from
        property real to
        property real stepSize: 0.05
        signal valuePicked(real millimetres)
        Layout.fillWidth: true
        spacing: 4
        RowLayout {
            Layout.fillWidth: true
            Label { text: mmSlider.title; Layout.fillWidth: true }
            Label { text: mmSlider.value.toFixed(2) + " mm"; font.bold: true }
        }
        Slider {
            Layout.fillWidth: true
            from: mmSlider.from; to: mmSlider.to; stepSize: mmSlider.stepSize
            value: mmSlider.value
            onMoved: mmSlider.valuePicked(Math.round(value * 100) / 100)
        }
    }

    ColumnLayout {
        width: parent.width
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                text: root.selectedActKeys.length > 0
                      ? (root.selectedActKeys.length + " key(s) selected")
                      : "All keys"
                font.bold: true
                Layout.fillWidth: true
            }
            Button {
                text: "WASD"
                implicitHeight: 26
                onClicked: root.selectKeysByLabelsRequested(["W", "A", "S", "D"])
            }
            Button {
                text: "All"
                implicitHeight: 26
                onClicked: root.clearSelectionRequested()
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            font.pixelSize: 11
            color: root.colMuted
            text: "Click a key on the keyboard to edit it, or Ctrl+click to select multiple keys. Leave empty to apply to all keys."
        }

        MillimetreSlider {
            title: "Actuation point"
            from: bridge.minTravelMm
            to: bridge.maxTravelMm
            stepSize: Math.max(0.05, bridge.travelStepMm)
            value: root.actPointMm
            onValuePicked: (mm) => root.actPointMmChangedByUser(mm)
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: bridge.hasRapidTrigger
            spacing: 6

            HDivider {}

            RowLayout {
                Layout.fillWidth: true
                Label { text: "Rapid Trigger"; font.bold: true; Layout.fillWidth: true }
                Switch {
                    checked: root.rtEnabled
                    onToggled: root.rtEnabledChangedByUser(checked)
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                enabled: root.rtEnabled
                opacity: enabled ? 1.0 : 0.45
                spacing: 4

                MillimetreSlider {
                    title: "Press sensitivity"
                    from: Math.max(0.05, bridge.travelStepMm)
                    to: Math.min(2.0, bridge.maxTravelMm)
                    value: root.rtPressMm
                    onValuePicked: (mm) => root.rtPressMmChangedByUser(mm)
                }

                MillimetreSlider {
                    title: "Release sensitivity"
                    from: Math.max(0.05, bridge.travelStepMm)
                    to: Math.min(2.0, bridge.maxTravelMm)
                    value: root.rtReleaseMm
                    onValuePicked: (mm) => root.rtReleaseMmChangedByUser(mm)
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: bridge.hasDeadzone
            spacing: 6

            HDivider {}

            RowLayout {
                Layout.fillWidth: true
                Label { text: "Deadzone"; font.bold: true; Layout.fillWidth: true }
                Switch {
                    checked: root.dzEnabled
                    onToggled: root.dzEnabledChangedByUser(checked)
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                enabled: root.dzEnabled
                opacity: enabled ? 1.0 : 0.45
                spacing: 4

                MillimetreSlider {
                    title: "Top deadzone"
                    from: 0.0; to: 1.0
                    value: root.dzTopMm
                    onValuePicked: (mm) => root.dzTopMmChangedByUser(mm)
                }

                MillimetreSlider {
                    title: "Bottom deadzone"
                    from: 0.0; to: 1.0
                    value: root.dzBottomMm
                    onValuePicked: (mm) => root.dzBottomMmChangedByUser(mm)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: bridge.hasLiveTravel
            Label { text: "Live travel test"; Layout.fillWidth: true }
            Switch {
                enabled: !bridge.isOfflinePreview
                checked: bridge.liveTravelActive
                onToggled: bridge.liveTravelActive = checked
            }
        }

        Button {
            Layout.fillWidth: true
            implicitHeight: 36
            highlighted: true
            icon.name: "dialog-ok-apply"
            enabled: !root.appBusy
            text: root.selectedActKeys.length > 0
                  ? ("Apply to " + root.selectedActKeys.length + " key(s)")
                  : "Apply to all keys"
            onClicked: bridge.applyActuation(
                root.selectedActKeys, root.actPointMm, root.rtEnabled,
                root.rtPressMm, root.rtReleaseMm, root.dzTopMm, root.dzBottomMm, root.dzEnabled)
        }

        Button {
            Layout.fillWidth: true
            icon.name: "download"
            text: "Read from keyboard"
            enabled: !root.appBusy && !bridge.isOfflinePreview
            onClicked: bridge.readActuation()
        }
    }
}
