import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A command such as keyboard.press(KEY_A), with its validation error below.
ColumnLayout {
    id: root

    // The placeholder, with an example, e.g. "Command, e.g. keyboard.tap(KEY_A)".
    property string label
    property alias text: field.text
    property string error
    property bool readOnly

    signal committed(string value)

    spacing: 2

    TextField {
        id: field
        objectName: "field"
        Layout.fillWidth: true
        placeholderText: root.label
        readOnly: root.readOnly
        // A locked field doesn't highlight, take focus or select; no hover
        // also hides the tooltip.
        hoverEnabled: !readOnly
        activeFocusOnPress: !readOnly
        selectByMouse: !readOnly
        // Dimmed, like the text of a locked ComboBox.
        color: readOnly ? palette.placeholderText : palette.text
        font.family: "monospace"
        onEditingFinished: root.committed(text)
    }
    Label {
        Layout.fillWidth: true
        visible: root.error !== ""
        text: root.error
        wrapMode: Text.WordWrap
        font.pixelSize: Theme.smallTextSize
        color: Theme.errorText
    }
}
