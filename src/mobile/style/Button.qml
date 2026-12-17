// Biblioglot's controls: a button is a pill (the mock-ups of 2026-12-16); a flat one shows its shape only when pressed.
import QtQuick
import QtQuick.Controls.Basic as B

B.Button {
    id: control
    background: Rectangle {
        implicitWidth: 64
        implicitHeight: 44
        radius: height / 2
        visible: !control.flat || control.down || control.checked || control.highlighted
        color: control.highlighted ? (control.down ? Qt.darker(control.palette.dark, 1.12) : control.palette.dark)
                                   : control.down ? Qt.darker(control.palette.button, 1.12) : control.palette.button
        border.color: control.highlighted || control.flat ? "transparent" : control.palette.mid
        border.width: 1
        opacity: control.enabled ? 1 : 0.5
    }
}
