// Biblioglot's controls: a dialog with rounded corners. Its title and its row of buttons have no fill of their own
// (Basic's square fills covered the corners), and the buttons are the app's pills.
import QtQuick
import QtQuick.Controls.Basic as B

B.Dialog {
    id: control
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
