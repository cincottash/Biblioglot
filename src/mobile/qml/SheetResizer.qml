// The top edge of a sheet sliding up from the bottom (the translation sheet, the Dictionary card): drag it for any
// height, kept for the next time; a quick flick up snaps the sheet to its full height, a quick flick down (or a height
// under a fifth of the screen) closes it; a double tap makes it as tall as its answer again (the owner's choice,
// 2026-12-19: "It should let me resize it so it's not all the way up or all the way down", and flicks that snap).
// Its full height stays under the status bar: at 92% of the screen its top edge went under it on a phone with
// buttons at the bottom, and Android took the drag there for its notifications, so the sheet stayed up.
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
    height: 44   // a finger's width: the handle and the space around it
    preventStealing: true

    property real startY: 0
    property real startHeight: 0
    property real lastY: 0
    property double lastTime: 0
    property real speed: 0   // the finger's speed, + downwards (smoothed over the last moves)

    function fingerY(mouse) { return mapToItem(null, mouse.x, mouse.y).y }

    onDoubleClicked: {
        snap.stop()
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
        const v = Date.now() - lastTime > 100 ? 0 : speed
        if (v > flickSpeed || h < area.sheet.screenHeight * 0.2) {
            area.sheet.dragHeight = -1
            area.sheet.close()
            return
        }
        const target = v < -flickSpeed ? area.sheet.maxHeight : h
        area.app.setOption(area.option, Math.round(target * 100 / area.sheet.screenHeight))
        snap.from = h
        snap.to = target
        snap.restart()
    }
    onCanceled: area.sheet.dragHeight = -1

    // The last bit of the way to the height let go at (a flick: the full height), quickly.
    NumberAnimation {
        id: snap
        target: area.sheet
        property: "dragHeight"
        duration: 160
        easing.type: Easing.OutCubic
        onFinished: area.sheet.dragHeight = -1
    }
}
