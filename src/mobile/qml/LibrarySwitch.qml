// Books or Audiobooks: the library's two parts (the drawing chosen on 2026-12-28). It scrolls away with what is under it.
import QtQuick
import QtQuick.Controls

Flow {
    id: parts
    property Theme theme
    property bool audio: false
    signal chosen(bool audio)
    spacing: 8

    component Part: Button {
        id: part
        property bool on: false
        implicitHeight: 44
        leftPadding: 18
        rightPadding: 18
        font.pixelSize: parts.theme.body
        font.weight: Font.Medium
        Accessible.name: text
        contentItem: Label { text: part.text; font: part.font; color: part.on ? parts.theme.accentText : parts.theme.fg; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
        background: Rectangle {
            radius: height / 2
            color: part.on ? parts.theme.accent : part.down ? parts.theme.surface : "transparent"
            border.color: part.on ? "transparent" : parts.theme.line
        }
    }
    Part { objectName: "partBooks"; text: qsTr("Books"); on: !parts.audio; onClicked: parts.chosen(false) }
    Part { objectName: "partAudiobooks"; text: qsTr("Audiobooks"); on: parts.audio; onClicked: parts.chosen(true) }
}
