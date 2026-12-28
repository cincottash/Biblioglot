// Recently Deleted (Settings › Safety): the highlights, notes and bookmarks deleted on this phone, by hand or by a sync
// with another device, newest first. Restore puts one back in its book, and on every device (the owner's request,
// 2026-11-29: "no highlights ever get deleted").
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Page {
    id: page
    property MobileApp app
    property Theme theme
    signal closeRequested()
    property var items: app.recentlyDeleted()
    property string message: ""

    function reload() { items = app.recentlyDeleted() }

    background: Rectangle { color: page.theme.bg }
    header: Rectangle {
        height: 56
        color: page.theme.surface
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 4
            anchors.rightMargin: 8
            BarButton {
                text: qsTr("‹ Back")
                theme: page.theme
                onClicked: page.closeRequested()
            }
            Label { text: qsTr("Recently Deleted"); font.pixelSize: page.theme.title; font.weight: Font.DemiBold; color: page.theme.fg; Layout.fillWidth: true; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 13; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight }
            BarButton {
                objectName: "deletedRestoreAll"
                visible: page.items.some(function(i) { return i.canRestore })
                text: qsTr("Restore All")
                theme: page.theme
                onClicked: {
                    const n = page.app.restoreAllDeleted()
                    page.message = n === 1 ? qsTr("1 restored.") : qsTr("%1 restored.").arg(n)
                    page.reload()
                }
            }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.theme.line }
    }

    ListView {
        id: list
        objectName: "deletedList"
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8
        clip: true
        model: page.items
        header: Column {
            width: list.width
            spacing: 6
            bottomPadding: 8
            Label {
                width: parent.width
                wrapMode: Text.Wrap
                font.pixelSize: page.theme.small
                color: page.theme.muted
                text: qsTr("Highlights, notes and bookmarks deleted here or on your other devices. Restore one to put it back in its book, on every device.")
            }
            Label {
                objectName: "deletedMessage"
                visible: page.message.length > 0
                width: parent.width
                wrapMode: Text.Wrap
                color: page.theme.fg
                text: page.message
            }
            Label {
                objectName: "deletedEmpty"
                visible: page.items.length === 0
                width: parent.width
                wrapMode: Text.Wrap
                color: page.theme.muted
                text: qsTr("Nothing has been deleted.")
            }
        }
        delegate: Rectangle {
            required property var modelData
            width: ListView.view.width
            height: row.implicitHeight + 20
            radius: 10
            color: page.theme.surface
            border.color: page.theme.line
            RowLayout {
                id: row
                anchors.fill: parent
                anchors.margins: 10
                spacing: 10
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: page.theme.fg; text: modelData.text }
                    Label { Layout.fillWidth: true; visible: modelData.note.length > 0; wrapMode: Text.Wrap; color: page.theme.fg; font.italic: true; text: modelData.note }
                    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: page.theme.small; color: page.theme.muted; text: modelData.book }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: page.theme.small
                        color: page.theme.muted
                        text: modelData.canRestore ? modelData.deleted
                                                   : modelData.deleted + " · " + qsTr("its book isn't in the library: add it to restore this")
                    }
                }
                Button {
                    objectName: "deletedRestore"
                    visible: modelData.canRestore
                    text: qsTr("Restore")
                    onClicked: {
                        if (page.app.restoreDeleted(modelData.uid)) page.message = qsTr("1 restored.")
                        page.reload()
                    }
                }
            }
        }
    }
}
