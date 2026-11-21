import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import GameFace

Pane {
    id: panel

    signal newProfileRequested()
    signal settingsRequested()
    signal blendshapesRequested()

    padding: 16

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignBaseline
                text: "game-face"
                font.pixelSize: Theme.titleTextSize
                font.bold: true
            }
            Label {
                Layout.alignment: Qt.AlignRight | Qt.AlignBaseline
                text: "v" + Qt.application.version
                opacity: 0.6
            }
        }

        RowLayout {
            Layout.fillWidth: true
            uniformCellSizes: true
            Button {
                Layout.fillWidth: true
                text: qsTr("Create profile")
                highlighted: true
                enabled: !App.settings.lockUi
                onClicked: panel.newProfileRequested()
            }
            Button {
                Layout.fillWidth: true
                // Highlighted while there are unsaved changes; a failed save
                // keeps it that way and reports the error in the status line.
                text: App.profilesDirty ? qsTr("Save profiles") : qsTr("Saved")
                highlighted: App.profilesDirty
                enabled: App.profilesDirty
                onClicked: App.saveProfiles()
            }
            Button {
                Layout.fillWidth: true
                text: qsTr("Remove profile")
                enabled: !App.settings.lockUi && App.profiles.count > 0
                onClicked: removeConfirm.open()
            }
        }

        Frame {
            Layout.fillWidth: true
            Layout.preferredHeight: 180
            padding: 0

            ListView {
                id: profileList
                anchors.fill: parent
                clip: true
                model: App.profiles
                currentIndex: App.profileIndex
                ScrollBar.vertical: ScrollBar {}

                delegate: ItemDelegate {
                    required property int index
                    required property string name
                    width: ListView.view.width
                    text: name
                    highlighted: index === App.profileIndex
                    // Rows, not the list, so a locked list still scrolls.
                    enabled: !App.settings.lockUi
                    onClicked: App.profileIndex = index
                }

                Label {
                    anchors.centerIn: parent
                    visible: profileList.count === 0
                    text: qsTr("No profiles yet")
                    opacity: 0.6
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            // Equal widths; otherwise the longer label gets the wider button.
            uniformCellSizes: true
            Button {
                Layout.fillWidth: true
                text: qsTr("Settings")
                onClicked: panel.settingsRequested()
            }
            Button {
                Layout.fillWidth: true
                text: qsTr("Blendshapes")
                onClicked: panel.blendshapesRequested()
            }
        }

        Button {
            Layout.fillWidth: true
            text: App.tracking ? qsTr("Stop tracking") : qsTr("Start tracking")
            highlighted: App.tracking
            enabled: !App.settings.lockUi
            onClicked: App.toggleTracking()
        }

        Button {
            Layout.fillWidth: true
            text: App.settings.lockUi ? qsTr("LOCKED") : qsTr("LOCK UI")
            checkable: true
            checked: App.settings.lockUi
            // Highlighted while locked, so it stands out.
            highlighted: App.settings.lockUi
            font.bold: App.settings.lockUi
            onToggled: App.settings.lockUi = checked
        }

        Label {
            Layout.fillWidth: true
            visible: !App.settings.allowInputSimulation
            wrapMode: Text.WordWrap
            color: Theme.warningText
            text: qsTr("Input simulation is off: bindings are evaluated but no keys or clicks are sent. Turn it on in Settings.")
        }

        Label {
            Layout.fillWidth: true
            visible: App.statusMessage !== ""
            wrapMode: Text.WordWrap
            color: Theme.errorText
            text: App.statusMessage
        }

        // Camera preview, mirrored like a mirror (as in the original app).
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 160
            color: "black"
            radius: 4
            clip: true

            Item {
                id: mirror
                anchors.fill: parent
                transform: Scale { origin.x: mirror.width / 2; xScale: -1 }

                VideoOutput {
                    id: videoOutput
                    anchors.fill: parent
                    fillMode: VideoOutput.PreserveAspectFit
                    visible: App.tracking
                    opacity: App.settings.webcamOpacity
                    Component.onCompleted: App.videoOutput = videoOutput
                }

                LandmarkOverlay {
                    anchors.fill: parent
                    source: App
                    contentRect: videoOutput.contentRect
                    opacity: App.settings.landmarksOpacity
                }
            }

            // Covered face parts read as neutral; say which, so a binding
            // that doesn't fire isn't a mystery.
            Label {
                anchors.bottom: parent.bottom
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottomMargin: 6
                width: Math.min(implicitWidth, parent.width - 12)
                visible: App.tracking && App.faceFound && App.coveredRegions.length > 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                color: "white"
                text: qsTr("Covered, reading as neutral: %1").arg(App.coveredRegions.join(", "))
                background: Rectangle { color: "black"; opacity: 0.6; radius: 3 }
                padding: 4
            }

            Label {
                anchors.centerIn: parent
                visible: !App.tracking || !App.faceFound
                color: "white"
                opacity: 0.7
                text: App.tracking ? qsTr("Looking for a face…") : qsTr("Tracking is off")
            }
        }
    }

    Dialog {
        id: removeConfirm
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Remove profile")
        standardButtons: Dialog.Yes | Dialog.No
        Label {
            text: qsTr("Remove the selected profile and its bindings?")
        }
        onAccepted: App.removeProfile()
    }
}
