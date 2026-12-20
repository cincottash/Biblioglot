// Biblioglot's controls: a dialog with rounded corners. Its title and its row of buttons have no fill of their own
// (Basic's square fills covered the corners), and the buttons are the app's pills.
import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.Basic as B

B.Dialog {
    id: control
    // Never under the phone's status bar or navigation bar (as the drop-down lists: ComboBox.qml). A dialog isn't an
    // item, so the window is found through its overlay.
    readonly property Item overlayItem: control.T.Overlay.overlay
    readonly property var appWindow: overlayItem ? overlayItem.Window.window : null
    topMargin: (appWindow && appWindow.safeTop !== undefined ? appWindow.safeTop : 0) + 6
    bottomMargin: (appWindow && appWindow.safeBottom !== undefined ? appWindow.safeBottom : 0) + 6
    background: Rectangle {
        radius: 16
        color: control.palette.window
        border.color: control.palette.mid
    }
    header: B.Label {
        text: control.title
        visible: control.title.length > 0
        elide: Text.ElideRight
        font.bold: true
        leftPadding: 12
        rightPadding: 12
        topPadding: 14
        bottomPadding: 6
    }
    footer: DialogButtonBox {
        visible: count > 0
    }
}
