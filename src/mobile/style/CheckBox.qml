// Biblioglot's controls: a check box with rounded corners, filled with the accent when ticked.
import QtQuick
import QtQuick.Shapes
import QtQuick.Controls.Basic as B

B.CheckBox {
    id: control
    // Long words wrap (Qt's own end in "…": a large font size, a small phone).
    contentItem: Text {
        leftPadding: control.indicator && !control.mirrored ? control.indicator.width + control.spacing : 0
        rightPadding: control.indicator && control.mirrored ? control.indicator.width + control.spacing : 0
        text: control.text
        textFormat: Text.PlainText
        font: control.font
        color: control.palette.windowText
        opacity: control.enabled ? 1 : 0.5
        wrapMode: Text.Wrap
        verticalAlignment: Text.AlignVCenter
    }
    indicator: Rectangle {
        implicitWidth: 24
        implicitHeight: 24
        x: control.text ? (control.mirrored ? control.width - width - control.rightPadding : control.leftPadding)
                        : control.leftPadding + (control.availableWidth - width) / 2
        y: control.topPadding + (control.availableHeight - height) / 2
        radius: 7
        color: control.checkState === Qt.Unchecked ? "transparent" : control.palette.dark
        border.color: control.checkState === Qt.Unchecked ? control.palette.mid : control.palette.dark
        border.width: 2
        opacity: control.enabled ? 1 : 0.5
        Shape {
            anchors.fill: parent
            visible: control.checkState === Qt.Checked
            ShapePath {
                strokeColor: control.palette.brightText
                strokeWidth: 2.6
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                startX: 6; startY: 12.5
                PathLine { x: 10.2; y: 16.6 }
                PathLine { x: 18; y: 8 }
            }
        }
        Rectangle {
            visible: control.checkState === Qt.PartiallyChecked
            anchors.centerIn: parent
            width: 12
            height: 3
            radius: 1.5
            color: control.palette.brightText
        }
    }
}
