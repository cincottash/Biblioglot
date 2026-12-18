// Biblioglot's controls: a text box with rounded corners, its edge in the accent while typing in it.
import QtQuick
import QtQuick.Controls.Basic as B

B.TextField {
    id: control
    background: Rectangle {
        implicitWidth: 200
        implicitHeight: 44
        radius: 12
        color: control.palette.base
        border.color: control.activeFocus ? control.palette.dark : control.palette.mid
        border.width: control.activeFocus ? 2 : 1
    }
}
