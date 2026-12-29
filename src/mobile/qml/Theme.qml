// Colors and sizes shared by the screens, from the reading theme (Paper, Sepia or Night).
import QtQuick

QtObject {
    property var colors: ({})
    readonly property color bg: colors.bg !== undefined ? colors.bg : "#FAF7F0"
    readonly property color fg: colors.fg !== undefined ? colors.fg : "#2B2721"
    readonly property color muted: colors.muted !== undefined ? colors.muted : "#7A7266"
    readonly property color accent: colors.accent !== undefined ? colors.accent : "#B5651D"
    readonly property color line: colors.line !== undefined ? colors.line : "#DDD5C6"
    readonly property color surface: colors.surface !== undefined ? colors.surface : "#F1ECE1"
    readonly property color pop: colors.pop !== undefined ? colors.pop : "#FFFFFF"
    // The rest of a slider's or a progress bar's track: to be seen on a card and on a sheet.
    readonly property color track: Qt.rgba(surface.r + (fg.r - surface.r) * 0.2, surface.g + (fg.g - surface.g) * 0.2, surface.b + (fg.b - surface.b) * 0.2, 1)
    readonly property bool dark: colors.dark === true
    // Text on the accent: dark on a light accent (the dark themes' amber), white on a dark one (the mock-ups of
    // 2026-12-16: white on amber was hard to read).
    readonly property color accentText: (0.299 * accent.r + 0.587 * accent.g + 0.114 * accent.b) > 0.6 ? "#1A1408" : "#FFFFFF"

    readonly property string serif: "Literata"
    // The phone's font size (Android's Settings > Display): 1 is the usual one (the owner's request, 2026-12-28).
    property real fontScale: 1
    readonly property int small: px(13)
    readonly property int body: px(15)
    readonly property int title: px(19)
    // A text size, as large as the phone wants it. Large text grows less, as Android itself does it: it is readable
    // already, and a heading would leave the screen.
    function px(size) { return Math.round(size * (1 + (fontScale - 1) * Math.min(1, 18 / size))) }
    readonly property int touch: 48          // the smallest comfortable touch target
}
