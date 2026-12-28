// What the translation sheet and the Dictionary card share. On an upright screen they slide up from the bottom; on a
// screen held sideways they are a panel beside the page, as tall as the screen (the owner's choice, 2026-12-28: a sheet
// from the bottom had no room there for a word's entry). The page makes room for the panel (ReaderPage).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Drawer {
    id: sheet
    property MobileApp app
    property Theme theme
    property BookPage page
    default property alias body: content.data
    property alias foot: footer.data   // stays at the bottom, under what scrolls
    property color paper: theme ? theme.pop : "white"
    property string option          // the setting keeping its height, in percent of the screen
    property string resizerName     // the tests' name for its top strip
    property real maxShare: 0.6     // as tall as its answer, up to this much of the screen
    // Beside the page: on its right, or on its left (over the practice kept there).
    property bool side: false
    property bool onLeft: false
    property real sideWidth: 350

    edge: !side ? Qt.BottomEdge : onLeft ? Qt.LeftEdge : Qt.RightEdge
    readonly property real insetLeft: side && onLeft && app ? app.safeLeft : 0
    readonly property real insetRight: side && !onLeft && app ? app.safeRight : 0
    leftPadding: insetLeft
    rightPadding: insetRight
    topPadding: side && app ? app.safeTop : 0
    bottomPadding: app ? app.safeBottom : 0
    width: side ? sideWidth + insetLeft + insetRight : (parent ? parent.width : 400)
    // As tall as its answer, or the height it was dragged to at its top edge (the owner's request, 2026-12-06), kept for
    // the next one; while dragging, the finger's height.
    readonly property real screenHeight: parent ? parent.height : 800
    // The tallest it gets (the full height): its top edge a thumb's width under the status bar, clear of Android's own
    // pull-down (the owner's choice, 2026-12-20; SheetResizer). `full`: at that height now, by the arrow, a flick up or
    // a drag all the way up, for this sheet only: the next one opens at its usual height.
    readonly property real maxHeight: screenHeight - (app ? app.safeTop : 0) - bottomPadding - 56
    property bool full: false
    property real dragHeight: -1
    readonly property int chosenPct: app ? (app.options[option] || 0) : 0
    // A height kept that is the full one (kept by the build before, which remembered it) counts as none.
    readonly property real keptHeight: chosenPct > 0 && screenHeight * chosenPct / 100 < maxHeight - 8 ? screenHeight * chosenPct / 100 : 0
    height: side ? screenHeight
                 : Math.min(maxHeight, dragHeight > 0 ? dragHeight
                                       : full ? maxHeight
                                       : keptHeight > 0 ? keptHeight
                                       : Math.min(content.implicitHeight + 64 + footer.room, screenHeight * maxShare)) + bottomPadding
    // Only its top edge resizes or closes it: a drag on the text scrolls it (the Drawer's own drag closed the sheet,
    // the owner's report, 2026-12-19). A Drawer that isn't interactive doesn't close on a tap outside, so the page
    // under it gets the tap and closes it (ReaderPage; a swipe there doesn't turn the page while a sheet is up).
    interactive: false
    modal: false
    // Focus when open: a popup that isn't modal gets Android's Back only with it (backCloses below).
    focus: true
    // Beside the page nothing is covered: the page stays as bright as it is, to read on beside the entry.
    dim: !side
    enter: Transition { NumberAnimation { property: "position"; to: 1.0; duration: 180; easing.type: Easing.OutCubic } }
    exit: Transition { NumberAnimation { property: "position"; to: 0.0; duration: 150; easing.type: Easing.InCubic } }
    onAboutToShow: flick.contentY = 0
    onClosed: full = false

    background: Rectangle {
        color: sheet.paper
        radius: sheet.side ? 0 : 14
        border.width: sheet.side ? 0 : 1
        border.color: sheet.theme.line
        Rectangle { visible: !sheet.side; width: parent.width; height: 14; anchors.bottom: parent.bottom; color: sheet.paper }
        // The line between the panel and the page.
        Rectangle { visible: sheet.side; x: sheet.onLeft ? parent.width - 1 : 0; width: 1; height: parent.height; color: sheet.theme.line }
        // The handle: pull down here to close the sheet (the owner's request, 2026-11-27).
        Rectangle {
            objectName: "sheetHandle"
            visible: !sheet.side
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: 18   // in the middle of the top strip (SheetResizer), level with its arrow
            width: 40
            height: 4
            radius: 2
            color: sheet.theme.muted
            opacity: 0.5
        }
    }

    // Android's Back closes the sheet. Qt closes a Drawer on Back only when it is interactive: this one isn't (a drag on
    // its text scrolls it), so Qt took the key and left the sheet open (found on the emulator, 2026-12-22: three
    // presses of Back did nothing). Escape: the same on the desktop build the tests use.
    Item {
        objectName: "backCloses"
        focus: true
        Keys.onBackPressed: (event) => { event.accepted = true; sheet.close() }
        Keys.onEscapePressed: (event) => { event.accepted = true; sheet.close() }
    }
    // The top strip (the bar and the arrow): any height, a flick up or the arrow for the full height, a flick down
    // closes it.
    SheetResizer {
        objectName: sheet.resizerName
        visible: !sheet.side
        sheet: sheet
        app: sheet.app
        option: sheet.option
    }
    // Beside the page: Close, in the panel's corner.
    IconButton {
        objectName: "sheetClose"
        visible: sheet.side
        z: 5
        anchors.right: parent.right
        anchors.rightMargin: 4
        anchors.top: parent.top
        implicitHeight: 40
        theme: sheet.theme
        iconName: "close"
        text: qsTr("Close")
        onClicked: sheet.close()
    }

    Flickable {
        id: flick
        objectName: "sheetFlick"
        anchors.fill: parent
        anchors.margins: sheet.side ? 16 : 20
        anchors.topMargin: 40   // under the top strip: its touches are the strip's, never the word's buttons'
        anchors.bottomMargin: footer.room > 0 ? footer.room : sheet.side ? 8 : 20
        // The sheet's width, whatever the lines: a long definition wraps instead of running off the screen.
        contentWidth: width
        contentHeight: content.implicitHeight
        flickableDirection: Flickable.VerticalFlick
        clip: true
        ColumnLayout {
            id: content
            width: flick.width
            spacing: 8
        }
    }
    // What stays in reach under a long entry, with a line over it.
    Column {
        id: footer
        objectName: "sheetFoot"
        readonly property real room: implicitHeight > 0 ? implicitHeight + 16 : 0
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: flick.anchors.margins
        anchors.rightMargin: flick.anchors.margins
        anchors.bottomMargin: 8
    }
    Rectangle {
        visible: footer.room > 0
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.bottomMargin: footer.room - 1
        height: 1
        color: sheet.theme.line
    }
}
