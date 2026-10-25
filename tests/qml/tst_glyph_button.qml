import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtTest
import "../../app/ui/qml"

// The binding card's header: the menu and close glyphs flush with the edges
// of the boxes below them.
Item {
    id: root
    width: 901
    height: 100

    RowLayout {
        id: header
        width: root.width

        GlyphButton {
            id: menuButton
            Layout.leftMargin: -glyphInset
            glyph: "menu"
        }
        Item { Layout.fillWidth: true }
        GlyphButton {
            id: closeButton
            Layout.rightMargin: -glyphInset
            glyph: "close"
        }
    }

    TestCase {
        name: "GlyphButton"
        when: windowShown

        function glyphBox(button) {
            const glyph = button.glyphItem
            const p = glyph.mapToItem(header, 0, 0)
            return { left: p.x, top: p.y, right: p.x + glyph.width, width: glyph.width }
        }

        function test_flushWithTheEdges() {
            waitForRendering(header)
            compare(glyphBox(menuButton).left, 0)
            compare(glyphBox(closeButton).right, header.width)
        }

        function test_wholePixels() {
            waitForRendering(header)
            for (const button of [menuButton, closeButton]) {
                const b = glyphBox(button)
                compare(b.left, Math.round(b.left), button.glyph + " left")
                compare(b.top, Math.round(b.top), button.glyph + " top")
                compare(button.glyphInset, Math.round(button.glyphInset), button.glyph + " inset")
            }
            compare(menuButton.glyphItem.width, 18)
            compare(menuButton.glyphItem.height, 12)
            compare(closeButton.glyphItem.width, 14)
            compare(closeButton.glyphItem.height, 14)
        }

        function test_clicks() {
            let clicked = 0
            const count = () => ++clicked
            closeButton.clicked.connect(count)
            mouseClick(closeButton)
            compare(clicked, 1)
            closeButton.clicked.disconnect(count)
        }
    }
}
