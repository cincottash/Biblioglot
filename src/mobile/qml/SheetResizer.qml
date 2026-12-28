// The top strip of a sheet sliding up from the bottom (the translation sheet, the Dictionary card): drag it for any
// height, kept for the next time; a quick flick up snaps the sheet to its full height, a quick flick down (or a height
// under a fifth of the screen) closes it; a double tap makes it as tall as its answer again (the owner's choice,
// 2026-12-19: "It should let me resize it so it's not all the way up or all the way down", and flicks that snap).
//
// At its right end, an arrow (the owner's request, 2026-12-20: "a little collapsible arrow that we could also click
// to automatically full screen it or minimize it", beside the bar, not in its place): up, the sheet goes to its full
// height; at the full height it points down and closes the sheet.
//
// The full height (the sheet's `full`) lasts for that sheet only: the next one opens at its usual height (the owner's
// choice, 2026-12-20). It stops a thumb's width under the status bar (the sheet's maxHeight): right under it, Android
// took a drag down for its own pull-down and the app's touch was cancelled; the sheet then went back to the height
// kept, the full one, and couldn't be dragged down ("it keeps snapping back up to the top while I'm in the middle of
// dragging it down"). A touch cancelled now leaves the sheet where the finger had it.
import QtQuick
import QtQuick.Controls

MouseArea {
    id: area
    property Drawer sheet
    property var app
    property string option         // the setting keeping the height (percent of the screen)
    readonly property real flickSpeed: 0.8   // logical pixels a millisecond: faster than this, the sheet snaps

    z: 5
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: parent.top
    height: 40   // a finger's width: the bar and the space around it (the sheet's own things start below it)
    preventStealing: true

    property real startY: 0
    property real startHeight: 0
    property real lastY: 0
    property double lastTime: 0
    property real speed: 0   // the finger's speed, + downwards (smoothed over the last moves)

    function fingerY(mouse) { return mapToItem(null, mouse.x, mouse.y).y }

    // Goes to a height (animated from where the sheet is), full or kept.
    function goTo(from, target, full) {
        area.sheet.full = full
        if (!full) area.app.setOption(area.option, Math.round(target * 100 / area.sheet.screenHeight))
        snap.from = from
        snap.to = target
        snap.restart()
    }
    // The finger let go (or its touch was taken away) at height `h`, moving at `v`.
    function settle(h, v, mayClose) {
        const max = area.sheet.maxHeight
        if (mayClose && (v > flickSpeed || h < area.sheet.screenHeight * 0.2)) {
            // From where the finger left it: the height goes back to the usual one only when the sheet is gone
            // (Connections below). Reset here, a sheet at its full height jumped up to it again and then closed (the
            // owner's report, 2026-12-28: "it sort of collapses once, opens full and then collapses fully again").
            snap.stop()
            area.sheet.close()
            return
        }
        // Flicked up, or dragged all the way up: the full height, for this sheet only.
        if (v < -flickSpeed || h >= max - 8) goTo(h, max, true)
        else goTo(h, Math.max(80, h), false)
    }

    Connections {
        target: area.sheet
        function onAboutToShow() { area.sheet.dragHeight = -1 }
        function onClosed() { area.sheet.dragHeight = -1 }
    }

    onDoubleClicked: {
        snap.stop()
        area.sheet.full = false
        area.sheet.dragHeight = -1
        area.app.setOption(area.option, 0)
    }
    onPressed: (mouse) => {
        snap.stop()
        startY = lastY = fingerY(mouse)
        lastTime = Date.now()
        speed = 0
        startHeight = area.sheet.height - area.sheet.bottomPadding
    }
    onPositionChanged: (mouse) => {
        const y = fingerY(mouse)
        const now = Date.now()
        if (now > lastTime) speed = 0.6 * (y - lastY) / (now - lastTime) + 0.4 * speed
        lastY = y
        lastTime = now
        area.sheet.dragHeight = Math.max(80, Math.min(area.sheet.maxHeight, startHeight - (y - startY)))
    }
    onReleased: {
        const h = area.sheet.dragHeight
        if (h < 0) return   // a tap
        // A finger that rested before letting go didn't flick.
        settle(h, Date.now() - lastTime > 100 ? 0 : speed, true)
    }
    // The touch taken away (Android's own gesture, say): the sheet stays where the finger had it, never closed.
    onCanceled: {
        const h = area.sheet.dragHeight
        if (h > 0) settle(h, 0, false)
    }

    // The last bit of the way to the height let go at (a flick: the full height), quickly.
    NumberAnimation {
        id: snap
        target: area.sheet
        property: "dragHeight"
        duration: 160
        easing.type: Easing.OutCubic
        onFinished: area.sheet.dragHeight = -1
    }

    IconButton {
        id: arrow
        objectName: "sheetArrow"
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        implicitWidth: 44
        implicitHeight: 40
        theme: area.sheet ? area.sheet.theme : null
        iconName: area.sheet && area.sheet.full ? "chevronDown" : "chevronUp"
        text: area.sheet && area.sheet.full ? qsTr("Close") : qsTr("Full Height")
        onClicked: {
            if (area.sheet.full) {
                area.sheet.close()
                return
            }
            snap.stop()
            area.goTo(area.sheet.height - area.sheet.bottomPadding, area.sheet.maxHeight, true)
        }
    }
}
