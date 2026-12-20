// The little bar that says a panel can be dragged (the owner's rule, 2026-12-20: "any screen that is draggable in any
// way needs to have that vertical and or horizontal bar on it like we have currently at the top when I'm dragging the
// practice menu up and down ... it's not obvious that I'm able to do that because the bar isn't there"): lying down
// on a panel dragged up or down, standing up on one dragged sideways, on the edge it is dragged by. It takes no
// touches of its own: the panel's drag does.
import QtQuick

Rectangle {
    property bool vertical: false   // standing up: a panel dragged to the left or the right
    property color tone: "gray"
    width: vertical ? 4 : 40
    height: vertical ? 40 : 4
    radius: 2
    color: tone
    opacity: 0.5
}
