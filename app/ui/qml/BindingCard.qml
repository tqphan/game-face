import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import GameFace

// One binding. Edits are written straight to the model (`model.role = value`).
Pane {
    id: card

    required property int index
    required property var model
    required property bool bindingEnabled
    required property bool simplified
    required property string blendshape
    required property real threshold
    required property string simpleStartCommand
    required property string simpleStopCommand
    required property string simpleStartCommandError
    required property string simpleStopCommandError
    required property var simpleAction
    required property bool simpleActive
    required property real liveValue
    required property string startExpression
    required property string startExpressionError
    required property string startCommand
    required property string startCommandError
    required property real startDebounce
    required property bool startActive
    required property string stopExpression
    required property string stopExpressionError
    required property string stopCommand
    required property string stopCommandError
    required property real stopDebounce
    required property bool stopActive

    readonly property bool locked: App.settings.lockUi

    Material.elevation: 2
    padding: 14
    opacity: bindingEnabled ? 1 : 0.6

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        RowLayout {
            Layout.fillWidth: true

            // The glyphs' outer edges are flush with the boxes below.
            GlyphButton {
                id: menuButton
                Layout.leftMargin: -glyphInset
                glyph: "menu"
                enabled: !card.locked
                ToolTip.visible: hovered && !bindingMenu.visible
                ToolTip.text: qsTr("Binding options")
                onClicked: bindingMenu.open()

                Menu {
                    id: bindingMenu
                    y: menuButton.height

                    // Checkable items toggle `checked` themselves, which would
                    // break the binding to the model; write the model, then
                    // bind again.
                    MenuItem {
                        text: qsTr("Simple")
                        checkable: true
                        checked: card.simplified
                        onTriggered: {
                            card.model.simplified = true
                            checked = Qt.binding(() => card.simplified)
                        }
                    }
                    MenuItem {
                        text: qsTr("Advanced")
                        checkable: true
                        checked: !card.simplified
                        onTriggered: {
                            card.model.simplified = false
                            checked = Qt.binding(() => !card.simplified)
                        }
                    }
                    MenuSeparator {}
                    MenuItem {
                        text: qsTr("Enabled")
                        checkable: true
                        checked: card.bindingEnabled
                        onTriggered: {
                            card.model.bindingEnabled = !card.bindingEnabled
                            checked = Qt.binding(() => card.bindingEnabled)
                        }
                    }
                }
            }
            Item { Layout.fillWidth: true }
            GlyphButton {
                Layout.rightMargin: -glyphInset
                glyph: "close"
                enabled: !card.locked
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Remove binding")
                onClicked: App.removeBinding(card.index)
            }
        }

        // Simple: one blendshape against a threshold.
        SimpleBindingEditor {
            Layout.fillWidth: true
            visible: card.simplified
            action: card.simpleAction
            startCommand: card.simpleStartCommand
            stopCommand: card.simpleStopCommand
            startCommandError: card.simpleStartCommandError
            stopCommandError: card.simpleStopCommandError
            keys: App.keyChoices
            buttons: App.mouseButtonChoices
            blendshapes: App.blendshapeNames
            blendshape: card.blendshape
            threshold: card.threshold
            liveValue: card.liveValue
            active: card.simpleActive
            locked: card.locked
            onThresholdEdited: (value) => card.model.threshold = value
            onBlendshapeEdited: (name) => card.model.blendshape = name
            onActionEdited: (changes) => card.model.simpleAction = changes
            onStartCommandCommitted: (value) => card.model.simpleStartCommand = value
            onStopCommandCommitted: (value) => card.model.simpleStopCommand = value
        }

        // Advanced: start and stop expressions.
        RowLayout {
            Layout.fillWidth: true
            visible: !card.simplified
            spacing: 12

            TriggerEditor {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                title: qsTr("Start")
                active: card.startActive && App.tracking
                expression: card.startExpression
                expressionError: card.startExpressionError
                command: card.startCommand
                commandError: card.startCommandError
                debounce: card.startDebounce
                locked: card.locked
                onExpressionCommitted: (value) => card.model.startExpression = value
                onCommandCommitted: (value) => card.model.startCommand = value
                onDebounceMoved: (value) => card.model.startDebounce = value
            }
            TriggerEditor {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                title: qsTr("Stop")
                active: card.stopActive && App.tracking
                expression: card.stopExpression
                expressionError: card.stopExpressionError
                command: card.stopCommand
                commandError: card.stopCommandError
                debounce: card.stopDebounce
                locked: card.locked
                onExpressionCommitted: (value) => card.model.stopExpression = value
                onCommandCommitted: (value) => card.model.stopCommand = value
                onDebounceMoved: (value) => card.model.stopDebounce = value
            }
        }
    }
}
