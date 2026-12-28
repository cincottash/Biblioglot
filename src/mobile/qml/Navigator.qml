// The book's Contents and its Notebook (highlights, notes and bookmarks), sliding in from the left. Tapping an
// entry goes there; a highlight or bookmark can be deleted from its row.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Drawer {
    id: nav
    property MobileApp app
    property Theme theme
    property int tab: 0   // 0 Contents, 1 Notebook
    signal exportRequested()
    signal importRequested()

    edge: Qt.LeftEdge
    topPadding: app ? app.safeTop : 0
    bottomPadding: app ? app.safeBottom : 0
    // Beside the camera, on a phone on its side: the words start after that strip, the panel's color goes on under it.
    // (Said here: since Qt 6.9 a drawer moves its words over by itself, past this panel's edge.)
    leftPadding: app ? app.safeLeft : 0
    rightPadding: 0
    // As wide as the screen: the panel, and beside it a strip that closes it. A touch there closes it at once, also one
    // that slips a little: Qt took that for a drag of the drawer and left it open, and the next swipe turned the page (the
    // owner's report, 2026-12-28: "I cannot close it without accidentally swiping the page").
    readonly property real panelWidth: Math.min(360, ((parent ? parent.width : 400) - leftPadding) * 0.88)
    width: parent ? parent.width : 400
    height: parent ? parent.height : 800
    background: Item { Rectangle { width: nav.leftPadding + nav.panelWidth; height: parent.height; color: nav.theme.surface } }
    MouseArea {
        objectName: "navigatorBeside"
        anchors.right: parent.right
        width: parent.width - nav.panelWidth
        height: parent.height
        preventStealing: true
        onPressed: nav.close()
    }
    // Dragged to the left, it closes: the bar on that edge says it can be dragged.
    GrabBar {
        objectName: "navigatorBar"
        vertical: true
        tone: nav.theme.muted
        z: 5
        anchors.right: panel.right
        anchors.rightMargin: 5
        anchors.verticalCenter: parent.verticalCenter
    }

    ColumnLayout {
        id: panel
        width: nav.panelWidth
        height: parent.height
        spacing: 0
        RowLayout {
        Layout.fillWidth: true
        spacing: 0
        TabBar {
            id: tabs
            Layout.fillWidth: true
            currentIndex: nav.tab
            onCurrentIndexChanged: nav.tab = currentIndex
            background: Rectangle { color: nav.theme.surface }
            Repeater {
                model: [qsTr("Contents"), qsTr("Notebook")]
                delegate: TabButton {
                    required property string modelData
                    required property int index
                    objectName: index === 0 ? "tabContents" : "tabNotebook"
                    text: modelData
                    height: 48
                    contentItem: Label {
                        text: parent.text
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        font.pixelSize: nav.theme.body
                        font.weight: nav.tab === index ? Font.DemiBold : Font.Normal
                        color: nav.tab === index ? nav.theme.accent : nav.theme.muted
                    }
                    background: Rectangle {
                        color: nav.theme.surface
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: nav.theme.accent; visible: nav.tab === index }
                    }
                }
            }
        }
        IconButton {
            objectName: "navigatorClose"
            theme: nav.theme
            iconName: "close"
            iconColor: nav.theme.muted
            text: qsTr("Close")
            onClicked: nav.close()
        }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: nav.theme.line }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: nav.tab

            ListView {
                id: contents
                objectName: "contentsList"
                clip: true
                model: nav.app ? nav.app.contents : []
                delegate: ItemDelegate {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    leftPadding: 16 + 16 * modelData.depth
                    contentItem: Label {
                        text: modelData.title
                        wrapMode: Text.Wrap
                        font.pixelSize: nav.theme.body
                        font.weight: modelData.current ? Font.DemiBold : Font.Normal
                        color: modelData.current ? nav.theme.accent : nav.theme.fg
                    }
                    background: Rectangle { color: parent.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent" }
                    onClicked: { nav.app.goToContents(index); nav.close() }
                }
                Label {
                    anchors.centerIn: parent
                    visible: contents.count === 0
                    text: qsTr("No Contents in This Book")
                    color: nav.theme.muted
                }
            }

            ColumnLayout {
            spacing: 0
            // Export the Notebook (share it or save it), or import highlights (a Kindle's, or a Notebook export).
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 8
                spacing: 8
                Button {
                    objectName: "notebookExport"
                    Layout.fillWidth: true
                    text: qsTr("Export…")
                    enabled: notes.count > 0
                    onClicked: nav.exportRequested()
                }
                Button {
                    objectName: "notebookImport"
                    Layout.fillWidth: true
                    text: qsTr("Import Highlights…")
                    onClicked: nav.importRequested()
                }
            }
            ListView {
                id: notes
                objectName: "notebookList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                model: nav.app ? nav.app.notebook : []
                delegate: Item {
                    id: entry
                    required property var modelData
                    width: ListView.view.width
                    height: rowLayout.implicitHeight + 24
                    Rectangle { anchors.fill: parent; color: tap.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent" }
                    MouseArea { id: tap; anchors.fill: parent; onClicked: { nav.app.goToAnnotation(entry.modelData.id); nav.close() } }
                    RowLayout {
                        id: rowLayout
                        x: 12
                        y: 12
                        width: parent.width - 24
                        spacing: 12
                        Rectangle {
                            Layout.alignment: Qt.AlignTop
                            Layout.topMargin: 4
                            width: 14
                            height: 14
                            radius: entry.modelData.kind === "bookmark" ? 2 : 7
                            color: entry.modelData.kind === "bookmark" ? "transparent" : entry.modelData.swatch
                            border.width: entry.modelData.kind === "bookmark" ? 2 : 0
                            border.color: entry.modelData.swatch
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                Layout.fillWidth: true
                                text: entry.modelData.kind !== "bookmark" ? "“" + entry.modelData.text + "”"
                                      : entry.modelData.word ? qsTr("Word Bookmark · %1").arg(entry.modelData.text)
                                                             : qsTr("Bookmark · %1").arg(entry.modelData.text)
                                wrapMode: Text.Wrap
                                maximumLineCount: 4
                                elide: Text.ElideRight
                                font.family: nav.theme.serif
                                font.pixelSize: nav.theme.body
                                color: nav.theme.fg
                            }
                            // A note, with a drawn pencil (the phone's fonts lack ✎, 2026-11-29).
                            RowLayout {
                                Layout.fillWidth: true
                                visible: entry.modelData.note.length > 0
                                spacing: 6
                                Icon {
                                    Layout.alignment: Qt.AlignTop
                                    name: "note"
                                    color: nav.theme.muted
                                    implicitWidth: 14
                                    implicitHeight: 14
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: entry.modelData.note
                                    wrapMode: Text.Wrap
                                    font.pixelSize: nav.theme.small
                                    color: nav.theme.fg
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: (entry.modelData.page ? qsTr("Page %1").arg(entry.modelData.page) : "") + (entry.modelData.chapter ? " · " + entry.modelData.chapter : "")
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                font.pixelSize: nav.theme.px(12)
                                color: nav.theme.muted
                            }
                        }
                        IconButton {
                            Layout.alignment: Qt.AlignTop
                            theme: nav.theme
                            iconName: "trash"
                            iconColor: nav.theme.muted
                            text: qsTr("Delete")
                            onClicked: nav.app.removeAnnotation(entry.modelData.id)
                        }
                    }
                }
                Label {
                    anchors.centerIn: parent
                    width: parent.width - 48
                    visible: notes.count === 0
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("No Highlights Yet") + "\n" + qsTr("Press and hold a word, then pick a color.")
                    color: nav.theme.muted
                }
            }
            }
        }
    }
}
