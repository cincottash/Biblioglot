// Biblioglot's controls: a switch whose track shows when it is off too (an outline; filled with the accent when on).
import QtQuick
import QtQuick.Controls.Basic as B

B.Switch {
    id: control
    indicator: Rectangle {
        implicitWidth: 46
        implicitHeight: 28
        x: control.text ? (control.mirrored ? control.width - width - control.rightPadding : control.leftPadding)
                        : control.leftPadding + (control.availableWidth - width) / 2
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: height / 2
        color: control.checked ? control.palette.dark : "transparent"
        border.color: control.checked ? control.palette.dark : control.palette.placeholderText
        border.width: 2
        opacity: control.enabled ? 1 : 0.5
        Rectangle {
            readonly property real size: control.checked ? 22 : 16
            width: size
            height: size
            radius: size / 2
            y: (parent.height - height) / 2
            x: control.checked ? parent.width - width - 3 : 5
            color: control.checked ? control.palette.brightText : control.palette.placeholderText
            Behavior on x { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
        }
    }
}
