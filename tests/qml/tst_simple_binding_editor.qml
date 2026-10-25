import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtTest
import "../../app/ui/qml"

// The simple binding editor, with the model's part played by the test: edits
// are recorded, and the binding is set by hand.
Item {
    id: root
    // Odd, so the boxes don't divide it evenly.
    width: 901
    height: 300

    property var edits: []
    property var blendshapeEdits: []
    property var thresholds: []

    // Laid out as in BindingCard: a row that sized itself from its own
    // width once froze the app here.
    ColumnLayout {
        width: root.width

        SimpleBindingEditor {
            id: editor
            Layout.fillWidth: true
            // One name longer than a third of the row, to be squeezed.
            keys: [{ value: "KEY_A", text: "A" }, { value: "KEY_SPACE", text: "Space" },
                   { value: "KEY_102ND", text: "Extra backslash (ISO keyboards), a name far wider than a third" }]
            buttons: [{ value: "BTN_LEFT", text: "Left" }, { value: "BTN_RIGHT", text: "Right" }]
            blendshapes: ["jawOpen", "mouthSmileLeft"]
            blendshape: "jawOpen"
            onThresholdEdited: (value) => root.thresholds = root.thresholds.concat([value])
            onBlendshapeEdited: (name) => root.blendshapeEdits = root.blendshapeEdits.concat([name])
            onActionEdited: (changes) => root.edits = root.edits.concat([changes])
        }
    }

    SignalSpy { id: startSpy; target: editor; signalName: "startCommandCommitted" }

    TestCase {
        name: "SimpleBindingEditor"
        when: windowShown

        function init() {
            editor.customChosen = false
            editor.locked = false
            editor.action = { kind: "holdKey", key: "KEY_A", button: "BTN_LEFT",
                              direction: "up", amount: 1, text: "" }
            root.edits = []
            root.blendshapeEdits = []
            root.thresholds = []
            startSpy.clear()
        }

        function child(name) { return findChild(editor, name) }

        function pick(combo, value) {
            const i = combo.indexOfValue(value)
            verify(i >= 0, value)
            combo.currentIndex = i
            combo.activated(i)
        }

        function test_showsTheAction() {
            compare(child("kind").currentText, "Hold a key")
            verify(child("key").visible)
            compare(child("key").currentText, "A")
            verify(!child("button").visible)
            verify(!child("startCommand").visible)
        }

        function test_pickingAKind() {
            pick(child("kind"), "click")
            compare(root.edits, [{ kind: "click" }])
        }

        function test_pickingAKey() {
            pick(child("key"), "KEY_SPACE")
            compare(root.edits, [{ key: "KEY_SPACE" }])
        }

        function test_buttonsAndScroll() {
            editor.action = { kind: "doubleClick", key: "KEY_A", button: "BTN_RIGHT",
                              direction: "up", amount: 1, text: "" }
            verify(!child("key").visible)
            verify(child("button").visible)
            compare(child("button").currentText, "Right")

            editor.action = { kind: "scroll", key: "KEY_A", button: "BTN_LEFT",
                              direction: "down", amount: 3, text: "" }
            verify(child("direction").visible)
            compare(child("direction").currentText, "Down")
            compare(child("amount").value, 3)
            pick(child("direction"), "left")
            compare(root.edits, [{ direction: "left" }])
        }

        function test_typeText() {
            editor.action = { kind: "typeText", key: "KEY_A", button: "BTN_LEFT",
                              direction: "up", amount: 1, text: "gg" }
            const field = child("text")
            verify(field.visible)
            compare(field.text, "gg")
            field.text = "gg wp"
            field.editingFinished()
            compare(root.edits, [{ text: "gg wp" }])
        }

        function test_unrecognisedCommandsShowAsCustom() {
            editor.startCommand = "mouse.move(10, 0)"
            editor.action = { kind: "custom", key: "KEY_SPACE", button: "BTN_LEFT",
                              direction: "up", amount: 1, text: "" }
            compare(child("kind").currentText, "Custom commands")
            verify(child("startCommand").visible)
            verify(child("stopCommand").visible)
            verify(!child("key").visible)
        }

        function test_choosingCustomKeepsTheCommands() {
            pick(child("kind"), "custom")
            compare(root.edits, [])  // the commands stay as they are
            verify(child("startCommand").visible)
            // Still custom, even though the commands are a hold-key action.
            compare(child("kind").currentText, "Custom commands")
            pick(child("kind"), "tapKey")
            compare(root.edits, [{ kind: "tapKey" }])
            verify(!child("startCommand").visible)
        }

        function test_pickingABlendshape() {
            const box = child("blendshape")
            compare(box.currentText, "jawOpen")
            box.currentIndex = 1
            box.activated(1)
            compare(root.blendshapeEdits, ["mouthSmileLeft"])
            compare(box.currentText, "jawOpen")  // until the model changes it
        }

        // Where `item` is in the editor's coordinates.
        function box(item) {
            const p = item.mapToItem(editor, 0, 0)
            return { left: p.x, right: p.x + item.width, width: item.width }
        }

        // Boxes on one row: whole pixels, `gap` apart, equal except the last,
        // which takes the 0 to count - 1 pixels left over, and flush with
        // both edges. `extra` is a last box that isn't one of the equal ones
        // (the scroll amount): it just ends the row.
        function checkRow(items, gap, extra) {
            let left = 0
            for (let i = 0; i < items.length; ++i) {
                const b = box(items[i])
                compare(b.left, left, items[i].objectName + " left")
                compare(b.width, Math.round(b.width), items[i].objectName + " whole pixels")
                if (i > 0 && i < items.length - 1)
                    compare(b.width, box(items[0]).width, items[i].objectName + " width")
                left = b.right + gap
            }
            const last = box(items[items.length - 1])
            compare(last.right, editor.width, "flush right")
            if (!extra) {
                const over = last.width - box(items[0]).width
                verify(over >= 0 && over < items.length,
                       items[items.length - 1].objectName + " is " + over + " px wider")
            }
        }

        function test_pixelAlignment() {
            const shape = child("blendshape"), kind = child("kind")
            waitForRendering(editor)
            checkRow([shape, kind, child("key")], 8)

            // Scroll: three equal boxes, then the amount.
            editor.action = { kind: "scroll", key: "KEY_A", button: "BTN_LEFT",
                              direction: "up", amount: 1, text: "" }
            waitForRendering(editor)
            checkRow([shape, kind, child("direction"), child("amount")], 8, true)
            compare(box(child("direction")).width, box(shape).width)

            // Halves, with the commands on a line of their own.
            pick(kind, "custom")
            waitForRendering(editor)
            checkRow([shape, kind], 8)
            checkRow([child("startCommand"), child("stopCommand")], 8)

            // However long the error messages are.
            editor.startCommandError = "unknown key 'KEY_NOPE' (expected a name like KEY_A)"
            editor.stopCommandError = "method 'keyboard.hold' is not allowed; " + "and a very long reason. ".repeat(12)
            waitForRendering(editor)
            checkRow([child("startCommand"), child("stopCommand")], 8)
            // The text boxes stay level, with or without a message under one.
            const fieldTop = (name) => findChild(child(name), "field").mapToItem(editor, 0, 0).y
            compare(fieldTop("stopCommand"), fieldTop("startCommand"))
            editor.startCommandError = ""
            waitForRendering(editor)
            compare(fieldTop("stopCommand"), fieldTop("startCommand"))
            editor.startCommandError = ""
            editor.stopCommandError = ""
        }

        // The level bar spans the boxes, and the thumb's center sits on the
        // threshold's place on it, within the half pixel a style may round
        // the thumb's position by.
        function test_thresholdOnTheLevelBar() {
            const level = child("level"), slider = child("threshold")
            waitForRendering(editor)
            compare(box(level).left, 0)
            compare(box(level).right, editor.width)
            for (const value of [0, 1, 37, 50, 99, 100]) {
                editor.threshold = value
                waitForRendering(editor)
                const handle = slider.handle
                const center = handle.mapToItem(editor, handle.width / 2, 0).x
                fuzzyCompare(center, value / 100 * level.width, 0.5, "threshold " + value)
            }
        }

        function test_thresholdAndLevel() {
            const slider = child("threshold")
            editor.threshold = 30
            compare(slider.value, 30)
            // As a drag does: assigning value would break its binding.
            slider.increase()
            slider.moved()
            compare(root.thresholds, [31])
            editor.liveValue = 70
            compare(child("level").value, 70)
        }

        // No action may leave the layout looping.
        function test_everyKindLaysOut() {
            for (const kind of editor.kinds) {
                pick(child("kind"), kind.value)
                editor.action = { kind: kind.value, key: "KEY_A", button: "BTN_LEFT",
                                  direction: "up", amount: 1, text: "" }
                waitForRendering(editor)
                verify(child("kind").width > 0, kind.value)
            }
        }

        function test_locked() {
            editor.locked = true
            verify(!child("kind").enabled)
            verify(!child("key").enabled)
        }
    }
}
