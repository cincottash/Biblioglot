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
}
