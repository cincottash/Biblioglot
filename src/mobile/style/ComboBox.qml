// Biblioglot's controls (the owner's report, 2026-12-16: square boxes beside rounded ones, "a lot of the UI is not
// consistent"): Qt's Basic controls, with the shapes of the app's mock-ups. A drop-down list: rounded, its list too.
import QtQuick
import QtQuick.Controls.Basic as B

B.ComboBox {
    id: control
    background: Rectangle {
        implicitWidth: 140
        implicitHeight: 44
        radius: 12
        color: control.down ? Qt.darker(control.palette.button, 1.08) : control.palette.button
        border.color: control.visualFocus ? control.palette.dark : control.palette.mid
        border.width: 1
        opacity: control.enabled ? 1 : 0.5
    }
    popup.background: Rectangle {
        radius: 12
        color: control.palette.base
        border.color: control.palette.mid
    }
    // Never under the phone's status bar or navigation bar (the window says how tall they are: Main.qml): a long list
    // (the voices) reached the top of the screen, its first entry under the status bar, where it couldn't be tapped
    // (the owner's report, 2026-12-20). Basic keeps the list this far from the window's edges and as tall as fits.
    readonly property var appWindow: control.Window.window
    popup.topMargin: (appWindow && appWindow.safeTop !== undefined ? appWindow.safeTop : 0) + 6
    popup.bottomMargin: (appWindow && appWindow.safeBottom !== undefined ? appWindow.safeBottom : 0) + 6
}
