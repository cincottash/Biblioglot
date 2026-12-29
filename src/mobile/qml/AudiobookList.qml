// The library's Audiobooks: each with its cover, its author and how long it is, or what is left of it. The ones listened to
// come first. Tap one for its page; press and hold for its menu.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Item {
    id: pane
    property MobileApp app
    property Theme theme
    readonly property var audio: app.audio
    signal booksRequested()
    signal openRequested(double id)

    ListView {
        id: list
        objectName: "audiobookList"
        anchors.fill: parent
        clip: true
        model: pane.audio.list
        header: Column {
            width: list.width
            leftPadding: 16
            topPadding: 14
            bottomPadding: 6
            LibrarySwitch {
                width: parent.width - 32
                theme: pane.theme
                audio: true
                onChosen: (audio) => { if (!audio) pane.booksRequested() }
            }
        }
        footer: Label {
            objectName: "audiobookNote"
            width: list.width
            leftPadding: 16
            rightPadding: 16
            topPadding: 8
            bottomPadding: 96   // clear of the + button
            wrapMode: Text.Wrap
            font.pixelSize: pane.theme.small + 1
            color: pane.theme.muted
            text: pane.audio.looking ? qsTr("Looking for audiobooks…")
                  : pane.audio.count === 0 ? qsTr("No audiobooks yet. The phone plays audiobooks that are on the phone: copy a folder over, then Add Audiobook.")
                  : pane.audio.shown === 0 ? qsTr("No audiobooks match.")
                  : qsTr("The phone plays audiobooks that are on the phone: copy a folder over, then Add Audiobook.")
        }
        delegate: ItemDelegate {
            id: row
            required property double audioId
            required property string title
            required property string author
            required property string detail
            required property url cover
            required property double heard
            objectName: "audiobook-" + title
            width: ListView.view.width
            implicitHeight: Math.max(88, words.implicitHeight + 24)
            leftPadding: 16
            rightPadding: 16
            topPadding: 8
            bottomPadding: 8
            Accessible.name: row.title
            contentItem: RowLayout {
                spacing: 14
                AudioCover {
                    Layout.preferredWidth: 72
                    Layout.preferredHeight: 72
                    theme: pane.theme
                    title: row.title
                    picture: row.cover
                }
                ColumnLayout {
                    id: words
                    Layout.fillWidth: true
                    spacing: 3
                    Label {
                        Layout.fillWidth: true
                        text: row.title
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        font.pixelSize: pane.theme.body + 1
                        font.weight: Font.DemiBold
                        color: pane.theme.fg
                    }
                    Label {
                        Layout.fillWidth: true
                        text: [row.author, row.detail].filter((s) => s.length > 0).join(" · ")
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        font.pixelSize: pane.theme.small + 1
                        color: pane.theme.muted
                    }
                    Rectangle {
                        visible: row.heard > 0.0005 && row.heard < 1
                        Layout.fillWidth: true
                        Layout.topMargin: 3
                        implicitHeight: 4
                        radius: 2
                        color: pane.theme.line
                        Rectangle { width: parent.width * Math.min(1, row.heard); height: parent.height; radius: 2; color: pane.theme.accent }
                    }
                }
            }
            background: Rectangle { color: row.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent" }
            onClicked: pane.openRequested(row.audioId)
            onPressAndHold: {
                menu.audioId = row.audioId
                menu.popup()
            }
        }
    }

    Menu {
        id: menu
        objectName: "audiobookMenu"
        property double audioId: 0
        MenuItem { text: qsTr("Open"); onTriggered: pane.openRequested(menu.audioId) }
        MenuItem { objectName: "audiobookRemove"; text: qsTr("Remove from Library…"); onTriggered: removeDialog.open() }
    }
    Dialog {
        id: removeDialog
        objectName: "audiobookRemoveDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 32, 420)
        modal: true
        title: qsTr("Remove from Library?")
        Label {
            width: Math.min(pane.width - 32, 420) - 48   // the dialog's width less its padding (not bound to the dialog: a loop)
            wrapMode: Text.Wrap
            color: pane.theme.fg
            text: qsTr("“%1” leaves the list. Its files stay on the phone, and its place is kept.").arg(pane.audio.titleOf(menu.audioId))
        }
        footer: DialogButtonBox {
            Button { text: qsTr("Cancel"); flat: true; onClicked: removeDialog.close() }
            Button { objectName: "audiobookRemoveYes"; text: qsTr("Remove"); highlighted: true; onClicked: { removeDialog.close(); pane.audio.remove(menu.audioId) } }
        }
    }
}
