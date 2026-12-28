// The first line of the translation sheet and of the Dictionary card: the word (or the dictionary's name) at the left,
// Highlight, Hear, Flip… at the right. Where they don't fit beside each other (a small screen, the panel beside the page,
// large letters) the title gets a line of its own, and the buttons wrap: none runs off the edge.
import QtQuick
import QtQuick.Controls

Item {
    id: head
    property var theme
    property string title: ""
    property bool small: false      // a dictionary's name, in small letters; otherwise the word or the sentence itself
    property int size: 17
    property int lines: 3
    property string titleName: ""   // the tests' name
    default property alias buttons: tools.data

    // Room for the title beside the buttons: all of it, or enough to wrap without breaking a word.
    readonly property bool beside: width - tools.width - 8 >= Math.min(measure.advanceWidth + 2, small ? 96 : 160)
    implicitHeight: beside ? Math.max(label.height, tools.height) : label.height + (tools.height > 0 ? tools.height + 2 : 0)

    TextMetrics {
        id: measure
        font: label.font
        text: head.title
    }
    Label {
        id: label
        objectName: head.titleName
        width: head.beside ? head.width - tools.width - 8 : head.width
        y: head.beside ? Math.max(0, (tools.height - height) / 2) : 0
        text: head.title
        wrapMode: Text.Wrap
        maximumLineCount: head.lines
        elide: Text.ElideRight
        font.family: head.small ? Qt.application.font.family : head.theme.serif
        font.pixelSize: head.theme.px(head.small ? 11 : head.size)
        font.weight: head.small ? Font.Normal : Font.DemiBold
        font.letterSpacing: head.small ? 1 : 0
        color: head.small ? head.theme.muted : head.theme.fg
    }
    Flow {
        id: tools
        readonly property real oneLine: {
            let w = 0
            for (let i = 0; i < children.length; ++i) if (children[i].visible) w += children[i].implicitWidth + spacing
            return Math.max(0, w - spacing)
        }
        x: head.width - width
        y: head.beside ? 0 : label.height + 2
        width: Math.min(head.width, oneLine)
        spacing: 4
    }
}
