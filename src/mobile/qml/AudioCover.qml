// An audiobook's square cover: its picture, or one drawn from its title in the color the library gives it. In small sizes the
// drawn one is only the color.
import QtQuick
import QtQuick.Controls

Rectangle {
    id: cover
    property Theme theme
    property string title: ""
    property string author: ""
    property url picture
    readonly property bool drawn: image.status !== Image.Ready
    radius: !drawn ? 4 : width > 100 ? 14 : 10
    color: Qt.hsla((title.length * 37 % 360) / 360, 0.35, theme.dark ? 0.3 : 0.7, 1)
    border.color: theme.line
    clip: true

    Label {
        visible: cover.drawn && cover.width >= 140
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: cover.width * 0.09
        height: parent.height * 0.62
        text: cover.title
        wrapMode: Text.Wrap
        font.family: cover.theme.serif
        font.weight: Font.DemiBold
        font.pixelSize: Math.max(14, Math.round(cover.width / 8))   // a cover, as its picture would be: not the phone's font size
        fontSizeMode: Text.Fit
        minimumPixelSize: 11
        elide: Text.ElideRight
        color: cover.theme.fg
    }
    Label {
        visible: cover.drawn && cover.width >= 140
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: cover.width * 0.09
        text: cover.author
        elide: Text.ElideRight
        font.pixelSize: Math.max(11, Math.round(cover.width / 17))
        color: cover.theme.fg
    }
    Image {
        id: image
        anchors.fill: parent
        anchors.margins: 1
        source: cover.picture
        asynchronous: true
        fillMode: Image.PreserveAspectCrop
        sourceSize.height: Math.min(800, Math.ceil(cover.width * Screen.devicePixelRatio))
    }
}
