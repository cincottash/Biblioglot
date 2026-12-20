// Biblioglot's controls: a menu with rounded corners.
import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.Basic as B

B.Menu {
    id: control
    // Never under the phone's status bar or navigation bar (as the drop-down lists: ComboBox.qml). A menu isn't an
    // item, so the window is found through its overlay.
    readonly property Item overlayItem: control.T.Overlay.overlay
    readonly property var appWindow: overlayItem ? overlayItem.Window.window : null
    topMargin: (appWindow && appWindow.safeTop !== undefined ? appWindow.safeTop : 0) + 6
    bottomMargin: (appWindow && appWindow.safeBottom !== undefined ? appWindow.safeBottom : 0) + 6
    background: Rectangle {
        implicitWidth: 200
        implicitHeight: 40
        radius: 12
        color: control.palette.base
        border.color: control.palette.mid
    }
}
