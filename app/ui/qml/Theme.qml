pragma Singleton
import QtQuick
import GameFace

// Text sizes and status colours. Everything else comes from the platform's
// style and palette.
QtObject {
    // Text sizes, scaled by Settings > Display > Text size. Windows set
    // textSize as their font, which every control inherits.
    readonly property real textScale: App.settings.textScale
    readonly property int textSize: Math.round(14 * textScale)
    readonly property int smallTextSize: Math.round(12 * textScale)
    readonly property int largeTextSize: Math.round(18 * textScale)
    readonly property int titleTextSize: Math.round(22 * textScale)

    // Status colours (Windows' critical, caution and success text colours),
    // readable on the window background in either theme.
    readonly property bool dark: App.settings.theme !== "light"
    readonly property color errorText: dark ? "#ff99a4" : "#c42b1c"
    readonly property color warningText: dark ? "#fce100" : "#9d5d00"
    readonly property color activeText: dark ? "#6ccb5f" : "#0f7b0f"
    // The level bar of a simple binding that isn't firing, while the UI is locked.
    readonly property color lockedLevel: "#8a8a8a"
}
