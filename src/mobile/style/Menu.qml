// Biblioglot's controls: a menu with rounded corners.
import QtQuick
import QtQuick.Controls.Basic as B

B.Menu {
    id: control
    background: Rectangle {
        implicitWidth: 200
        implicitHeight: 40
        radius: 12
        color: control.palette.base
        border.color: control.palette.mid
    }
}
