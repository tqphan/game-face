import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A simple binding: the threshold over the live level, the blendshape, and
// what it does, picked from a list ("Hold a key", "Click", ...) instead of
// typed as commands. The model turns the action into the start and stop
// commands; "Custom commands" edits those directly, on a line of their own.
//
// Edges line up to the pixel: the level bar spans the row of boxes below it,
// the threshold thumb's center sits on its value on that bar, and boxes that
// share a row are whole pixels wide and equal (the last takes what's left).
// Every box has its share as its preferred width, the last one too: left to
// its content (a long key name or error message), it would claim more and
// squeeze the others.
ColumnLayout {
    id: root

    // {kind, key, button, direction, amount, text}; kind is "custom" when
    // the commands aren't one of the actions.
    property var action: ({ kind: "none" })
    property string startCommand
    property string stopCommand
    property string startCommandError
    property string stopCommandError
    // [{value, text}]
    property var keys: []
    property var buttons: []
    property var blendshapes: []
    property string blendshape
    property real threshold
    property real liveValue
    property bool active
    property bool locked

    signal thresholdEdited(real value)
    signal blendshapeEdited(string name)
    // Only the fields that changed, e.g. {key: "KEY_A"}.
    signal actionEdited(var changes)
    signal startCommandCommitted(string value)
    signal stopCommandCommitted(string value)

    // Picking "Custom commands" keeps the command fields open even once
    // what's typed matches an action.
    property bool customChosen: false
    readonly property string kind: customChosen ? "custom" : action.kind
    // Something sits beside the action list: a key, a button, ... Custom
    // commands go on a line of their own.
    readonly property bool hasDetails: kind !== "none" && kind !== "custom" && !kind.startsWith("headMouse")

    readonly property var kinds: [
        { value: "none", text: qsTr("Do nothing") },
        { value: "holdKey", text: qsTr("Hold a key") },
        { value: "tapKey", text: qsTr("Press a key") },
        { value: "typeText", text: qsTr("Type text") },
        { value: "holdButton", text: qsTr("Hold a mouse button") },
        { value: "click", text: qsTr("Click") },
        { value: "doubleClick", text: qsTr("Double-click") },
        { value: "scroll", text: qsTr("Scroll") },
        { value: "headMouseToggle", text: qsTr("Head mouse: turn on or off") },
        { value: "headMouseOnWhileHeld", text: qsTr("Head mouse: on while held") },
        { value: "headMousePauseWhileHeld", text: qsTr("Head mouse: pause while held") },
        { value: "headMouseRecenter", text: qsTr("Head mouse: recenter") },
        { value: "headMouseCalibrate", text: qsTr("Head mouse: calibrate") },
        { value: "custom", text: qsTr("Custom commands") }
    ]
    readonly property var directions: [
        { value: "up", text: qsTr("Up") },
        { value: "down", text: qsTr("Down") },
        { value: "left", text: qsTr("Left") },
        { value: "right", text: qsTr("Right") }
    ]

    function indexIn(list, value) {
        return list.findIndex(item => item.value === value)
    }

    // Shows `value` from `choices` ([{value, text}]). Picking one emits
    // picked() and goes back to showing `value`, which the model updates.
    component ChoiceBox: ComboBox {
        id: box
        property var choices: []
        property string value
        property bool locked
        signal picked(string value)

        function shownIndex() {
            return box.choices.findIndex(item => item.value === box.value)
        }

        model: box.choices
        textRole: "text"
        valueRole: "value"
        implicitContentWidthPolicy: ComboBox.WidestText
        currentIndex: box.shownIndex()
        enabled: !box.locked
        onActivated: (i) => {
            box.picked(box.choices[i].value)
            box.currentIndex = Qt.binding(() => box.shownIndex())
        }
    }

    // Whole pixels wide, `count` to a row of `width` with `gap` between.
    function share(width, count, gap) {
        return Math.max(0, Math.floor((width - (count - 1) * gap) / count))
    }

    spacing: 8

    Item {
        objectName: "thresholdRow"
        Layout.fillWidth: true
        implicitHeight: thresholdSlider.implicitHeight

        ProgressBar {
            objectName: "level"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            from: 0
            to: 100
            value: root.liveValue
            // Green while firing; otherwise the system accent, like the
            // Blendshapes dialog, or gray while the UI is locked.
            palette.accent: root.active ? Theme.activeText
                          : root.locked ? Theme.lockedLevel : root.palette.accent
        }
        Slider {
            id: thresholdSlider
            objectName: "threshold"
            // No padding, and half a thumb past each end, so the thumb's
            // center travels exactly the bar's length.
            anchors.fill: parent
            anchors.leftMargin: -handle.width / 2
            anchors.rightMargin: -handle.width / 2
            leftPadding: 0
            rightPadding: 0
            from: 0
            to: 100
            stepSize: 1
            value: root.threshold
            enabled: !root.locked
            onMoved: root.thresholdEdited(value)
            // Only the thumb: the level bar underneath is the track. Hidden
            // rather than replaced, which native styles don't allow.
            background.visible: false
            ToolTip.visible: pressed
            ToolTip.text: qsTr("Threshold: %1").arg(Math.round(value))
        }
    }

    RowLayout {
        id: row
        // The dropdowns are the same width: thirds with a key, button, ...
        // beside the action, halves without; the scroll amount comes out of
        // the row first. From the editor's width: a row with nothing to fill
        // would shrink to its items, and a share of its own width would
        // shrink it forever.
        readonly property int columns: root.hasDetails ? 3 : 2
        readonly property real reserved: amount.visible ? amount.implicitWidth + spacing : 0
        readonly property real slot: root.share(root.width - reserved, columns, spacing)
        Layout.fillWidth: true
        spacing: 8

        ComboBox {
            id: blendshapeBox
            objectName: "blendshape"
            Layout.preferredWidth: row.slot
            model: root.blendshapes
            currentIndex: root.blendshapes.indexOf(root.blendshape)
            enabled: !root.locked
            onActivated: (i) => {
                root.blendshapeEdited(root.blendshapes[i])
                blendshapeBox.currentIndex = Qt.binding(() => root.blendshapes.indexOf(root.blendshape))
            }
        }
        ChoiceBox {
            objectName: "kind"
            Layout.preferredWidth: row.slot
            Layout.fillWidth: !root.hasDetails
            locked: root.locked
            choices: root.kinds
            value: root.kind
            onPicked: (kind) => {
                root.customChosen = kind === "custom"
                if (kind !== "custom")
                    root.actionEdited({ kind: kind })
            }
        }
        ChoiceBox {
            objectName: "key"
            Layout.preferredWidth: row.slot
            Layout.fillWidth: true
            locked: root.locked
            visible: root.kind === "holdKey" || root.kind === "tapKey"
            choices: root.keys
            value: root.action.key ?? ""
            onPicked: (value) => root.actionEdited({ key: value })
        }
        ChoiceBox {
            objectName: "button"
            Layout.preferredWidth: row.slot
            Layout.fillWidth: true
            locked: root.locked
            visible: root.kind === "holdButton" || root.kind === "click" || root.kind === "doubleClick"
            choices: root.buttons
            value: root.action.button ?? ""
            onPicked: (value) => root.actionEdited({ button: value })
        }
        ChoiceBox {
            objectName: "direction"
            Layout.preferredWidth: row.slot
            locked: root.locked
            visible: root.kind === "scroll"
            choices: root.directions
            value: root.action.direction ?? ""
            onPicked: (value) => root.actionEdited({ direction: value })
        }
        SpinBox {
            id: amount
            objectName: "amount"
            Layout.fillWidth: true
            visible: root.kind === "scroll"
            from: 1
            to: 50
            value: root.action.amount ?? 1
            editable: true
            enabled: !root.locked
            onValueModified: root.actionEdited({ amount: value })
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Wheel notches")
        }
        TextField {
            objectName: "text"
            Layout.preferredWidth: row.slot
            Layout.fillWidth: true
            visible: root.kind === "typeText"
            placeholderText: qsTr("Text to type")
            text: root.action.text ?? ""
            readOnly: root.locked
            hoverEnabled: !readOnly
            activeFocusOnPress: !readOnly
            selectByMouse: !readOnly
            color: readOnly ? palette.placeholderText : palette.text
            onEditingFinished: if (text !== root.action.text) root.actionEdited({ text: text })
        }
    }

    RowLayout {
        id: commands
        Layout.fillWidth: true
        // A wider gap below the boxes than above them.
        Layout.topMargin: 8
        visible: root.kind === "custom"
        spacing: 8

        CommandField {
            objectName: "startCommand"
            // The text boxes line up; an error message hangs below.
            Layout.alignment: Qt.AlignTop
            Layout.preferredWidth: root.share(root.width, 2, commands.spacing)
            // A layout itself, which fills by default; the stop field takes
            // the pixel left over.
            Layout.fillWidth: false
            label: qsTr("Start command, e.g. keyboard.press(KEY_A)")
            text: root.startCommand
            error: root.startCommandError
            readOnly: root.locked
            onCommitted: (value) => root.startCommandCommitted(value)
        }
        CommandField {
            objectName: "stopCommand"
            Layout.alignment: Qt.AlignTop
            Layout.preferredWidth: root.share(root.width, 2, commands.spacing)
            Layout.fillWidth: true
            label: qsTr("Stop command, e.g. keyboard.release(KEY_A)")
            text: root.stopCommand
            error: root.stopCommandError
            readOnly: root.locked
            onCommitted: (value) => root.stopCommandCommitted(value)
        }
    }
}
