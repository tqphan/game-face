pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Shapes

// A tool button with a vector glyph whose edges are whole pixels, unlike a
// text glyph's, so it can line up with the boxes around it: give the layout
// a margin of -glyphInset on the side that should be flush.
ToolButton {
    id: button

    // "menu" (three bars) or "close" (an X).
    property string glyph: "menu"
    // From the button's edge to the glyph's.
    readonly property real glyphInset: (width - glyphItem.width) / 2
    readonly property alias glyphItem: glyphItem

    readonly property color glyphColor: enabled ? Material.foreground : Material.hintTextColor

    contentItem: Item {
        implicitWidth: glyphItem.width
        implicitHeight: glyphItem.height

        Item {
            id: glyphItem
            objectName: "glyph"
            anchors.centerIn: parent
            width: button.glyph === "menu" ? 18 : 14
            height: button.glyph === "menu" ? 12 : 14

            Repeater {
                model: button.glyph === "menu" ? 3 : 0
                Rectangle {
                    required property int index
                    y: index * 5
                    width: glyphItem.width
                    height: 2
                    color: button.glyphColor
                }
            }
            // A 14 px X whose arm ends are cut square to the glyph's box, so
            // it fills the box exactly. Each arm end is 2.5 px along the edge,
            // so the arms are 2.5 / √2 ≈ 1.8 px thick.
            Shape {
                visible: button.glyph === "close"
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeWidth: -1
                    fillColor: button.glyphColor
                    startX: 0; startY: 0
                    PathLine { x: 2.5; y: 0 }
                    PathLine { x: 7; y: 4.5 }
                    PathLine { x: 11.5; y: 0 }
                    PathLine { x: 14; y: 0 }
                    PathLine { x: 14; y: 2.5 }
                    PathLine { x: 9.5; y: 7 }
                    PathLine { x: 14; y: 11.5 }
                    PathLine { x: 14; y: 14 }
                    PathLine { x: 11.5; y: 14 }
                    PathLine { x: 7; y: 9.5 }
                    PathLine { x: 2.5; y: 14 }
                    PathLine { x: 0; y: 14 }
                    PathLine { x: 0; y: 11.5 }
                    PathLine { x: 4.5; y: 7 }
                    PathLine { x: 0; y: 2.5 }
                    PathLine { x: 0; y: 0 }
                }
            }
        }
    }
}
