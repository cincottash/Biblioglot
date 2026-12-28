// Biblioglot's controls: a button is a pill (the mock-ups of 2026-12-16); a flat one shows its shape only when pressed.
import QtQuick
import QtQuick.Controls.Basic as B

B.Button {
    id: control
    // Words with no room (a large font size on a narrow phone) get smaller, and only then end in "…".
    contentItem: Text {
        text: control.text
        textFormat: Text.PlainText
        font: control.font
        fontSizeMode: Text.HorizontalFit
        minimumPixelSize: 11
        elide: Text.ElideRight
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        color: control.checked || control.highlighted ? control.palette.brightText
               : control.flat && !control.down ? (control.visualFocus ? control.palette.highlight : control.palette.windowText)
                                               : control.palette.buttonText
    }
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
