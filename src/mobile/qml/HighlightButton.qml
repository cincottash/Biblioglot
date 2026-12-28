// The sheets' Highlight button (as on the desktop, where the translation and the dictionary card have one at the top;
// the owner's request, 2026-11-29): the looked-up words highlighted in the color used last, or their highlight taken
// away when they already have one. Felt when done (MobileApp.highlight vibrates). Call refresh() when the sheet opens.
import QtQuick
import QtQuick.Controls
import FreeReaderMobile

AbstractButton {
    id: hb
    property MobileApp app
    property var theme
    property BookPage page
    property string current: ""   // the words' highlight color when the sheet opened ("": none)
    property bool done: false

    function refresh() {
        done = false
        current = (app && page && page.hasSelection) ? app.highlightColorAt(page) : ""
    }
    readonly property string colorKey: current !== "" ? current
                                       : (app && app.highlightColors.length > 0 ? app.highlightColors[0].key : "yellow")
    readonly property color swatch: {
        const list = app ? app.highlightColors : []
        for (let i = 0; i < list.length; ++i) if (list[i].key === colorKey) return list[i].swatch
        return "#F3D36B"
    }

    visible: page !== null && (page.hasSelection || done)
    enabled: !done
    // A finger's height, level with the icons beside it; its outline is lower.
    implicitHeight: 48
    topInset: 6
    bottomInset: 6
    implicitWidth: row.implicitWidth + 20
    Accessible.name: label.text
    background: Rectangle {
        radius: 18
        color: hb.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.2) : "transparent"
        border.color: hb.theme ? hb.theme.line : "gray"
        border.width: 1
    }
    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 8
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 14
                height: 14
                radius: 7
                color: hb.swatch
                border.width: hb.current !== "" && !hb.done ? 2 : 0
                border.color: hb.theme ? hb.theme.fg : "black"
            }
            Label {
                id: label
                anchors.verticalCenter: parent.verticalCenter
                text: hb.done ? (hb.current !== "" ? qsTr("Highlight Removed") : qsTr("Highlighted"))
                              : hb.current !== "" ? qsTr("Remove Highlight") : qsTr("Highlight")
                font.pixelSize: hb.theme.px(14)
                color: hb.theme ? (hb.done ? hb.theme.muted : hb.theme.fg) : "black"
            }
        }
    }
    onClicked: {
        if (!app || !page || !page.hasSelection) return
        app.highlight(page, colorKey)
        done = true
    }
}
