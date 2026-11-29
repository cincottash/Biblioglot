// Pull to refresh (the owner's request, 2026-11-29): a line above a list's first row, seen while the list is pulled
// down past its top; letting go beyond the line asks for a refresh (the library listed again, and a sync when signed
// in). Put inside the list or grid it belongs to.
import QtQuick
import QtQuick.Controls

Label {
    id: pull
    required property Flickable view
    property var theme
    property bool busy: false          // a sync running: says so
    readonly property real distance: Math.max(0, view.originY - view.contentY)
    readonly property bool armed: distance > 90
    signal refresh()

    parent: view.contentItem
    x: (view.width - width) / 2
    y: view.originY - height - 18
    visible: distance > 8
    text: pull.busy ? qsTr("Syncing…") : pull.armed ? qsTr("Release to Refresh") : qsTr("Pull to Refresh")
    color: pull.theme ? pull.theme.muted : "gray"
    font.pixelSize: pull.theme ? pull.theme.small : 14

    Connections {
        target: pull.view
        function onDragEnded() {
            if (pull.armed) pull.refresh()
        }
    }
}
