// Biblioglot's controls: a dialog's row of buttons. The buttons are the app's pills (Basic's row makes square ones of
// its own), and the row has no fill of its own, so the dialog's rounded corners show.
import QtQuick
import QtQuick.Controls.Basic as B

B.DialogButtonBox {
    id: control
    spacing: 8
    padding: 12
    delegate: Button {
        flat: true
    }
    background: Item {
        implicitHeight: 44
    }
}
