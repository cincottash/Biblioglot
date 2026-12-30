// A book's Details (as on the desktop; the look the owner chose, 2026-12-29): its cover, title and author, the language and
// whether it is Spain's Spanish or Latin America's, how far it is read, when it was added, and its description. From the
// menu of a book held. Nothing is changed here (Edit Details… does that).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Page {
    id: page
    objectName: "bookDetailsPage"
    property MobileApp app
    property Theme theme
    property int bookId: 0
    signal closeRequested()
    property var d: ({})
    property bool asked: false   // Open was tapped: what the app says about it shows here

    Component.onCompleted: {
        d = app.bookDetails(bookId)
        app.readInsides(bookId)
    }
    Connections {   // out of the book's own file, a moment later
        target: page.app
        function onInsidesRead(id, more) { if (id === page.bookId) page.d = Object.assign({}, page.d, more) }
    }

    background: Rectangle { color: page.theme.bg }
    header: Rectangle {
        height: 56
        color: page.theme.surface
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 4
            anchors.rightMargin: 8
            BarButton { objectName: "bookDetailsBack"; text: qsTr("‹ Back"); theme: page.theme; onClicked: page.closeRequested() }
            Label { text: qsTr("Details"); font.pixelSize: page.theme.title; font.weight: Font.DemiBold; color: page.theme.fg; Layout.fillWidth: true; elide: Text.ElideRight }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.theme.line }
    }

    component Fact: RowLayout {
        id: fact
        property string name: ""
        property string value: ""
        property string under: ""
        property string valueName: ""
        visible: value.length > 0
        width: parent ? parent.width : 0
        spacing: 16
        Label {
            Layout.preferredWidth: facts.nameWidth
            Layout.alignment: Qt.AlignTop
            text: fact.name
            font.pixelSize: page.theme.body
            color: page.theme.muted
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 1
            Label { objectName: fact.valueName; Layout.fillWidth: true; text: fact.value; wrapMode: Text.Wrap; font.pixelSize: page.theme.body; color: page.theme.fg }
            Label {
                objectName: fact.valueName + "Reason"
                Layout.fillWidth: true
                visible: fact.under.length > 0
                text: fact.under
                wrapMode: Text.Wrap
                font.pixelSize: page.theme.small
                color: page.theme.muted
            }
        }
    }

    Flickable {
        id: flick
        objectName: "bookDetailsFlick"
        anchors.fill: parent
        contentHeight: column.implicitHeight + 40
        clip: true
        ScrollBar.vertical: ScrollBar {}
        Column {
            id: column
            x: Math.round((flick.width - width) / 2)
            y: 18
            width: Math.min(flick.width - 36, 640)
            spacing: 18
            RowLayout {
                width: parent.width
                spacing: 16
                Rectangle {
                    Layout.preferredWidth: 112
                    // As high as its picture, so no color shows beside it.
                    Layout.preferredHeight: cover.status === Image.Ready ? Math.min(200, Math.round(112 * cover.implicitHeight / Math.max(1, cover.implicitWidth))) : 168
                    Layout.alignment: Qt.AlignTop
                    radius: 6
                    clip: true
                    color: cover.status === Image.Ready ? "transparent" : Qt.hsla(((page.d.title || "").length * 37 % 360) / 360, 0.35, page.theme.dark ? 0.3 : 0.7, 1)
                    Image {
                        id: cover
                        objectName: "bookDetailsCover"
                        anchors.fill: parent
                        visible: page.d.hasCover === true
                        source: page.d.hasCover === true ? "image://covers/" + page.bookId : ""
                        asynchronous: true
                        fillMode: Image.PreserveAspectFit
                        sourceSize.height: 600
                    }
                    Label {
                        visible: page.d.hasCover !== true
                        anchors.fill: parent
                        anchors.margins: 10
                        text: page.d.title || ""
                        wrapMode: Text.Wrap
                        font.family: page.theme.serif
                        font.pixelSize: 16   // a cover, as its picture would be: not the phone's font size
                        fontSizeMode: Text.Fit
                        minimumPixelSize: 9
                        elide: Text.ElideRight
                        color: page.theme.fg
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    spacing: 4
                    Label {
                        objectName: "bookDetailsTitle"
                        Layout.fillWidth: true
                        text: page.d.title || ""
                        wrapMode: Text.Wrap
                        font.pixelSize: page.theme.title
                        font.weight: Font.DemiBold
                        color: page.theme.fg
                    }
                    Label {
                        objectName: "bookDetailsAuthor"
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: page.d.author || ""
                        wrapMode: Text.Wrap
                        font.pixelSize: page.theme.body
                        color: page.theme.muted
                    }
                }
            }
            Column {
                id: facts
                width: parent.width
                spacing: 9
                // As wide as the longest name, in every language and font size.
                readonly property real nameWidth: Math.ceil(Math.max(languageWidth.advanceWidth, progressWidth.advanceWidth, addedWidth.advanceWidth)) + 2
                TextMetrics { id: languageWidth; font.pixelSize: page.theme.body; font.family: page.font.family; text: qsTr("Language") }
                TextMetrics { id: progressWidth; font.pixelSize: page.theme.body; font.family: page.font.family; text: qsTr("Progress") }
                TextMetrics { id: addedWidth; font.pixelSize: page.theme.body; font.family: page.font.family; text: qsTr("Added") }
                Fact { name: qsTr("Language"); value: page.d.language || ""; under: page.d.reason || ""; valueName: "bookDetailsLanguage" }
                Fact { name: qsTr("Progress"); value: page.d.progress || ""; valueName: "bookDetailsProgress" }
                Fact { name: qsTr("Added"); value: page.d.added || ""; valueName: "bookDetailsAdded" }
            }
            Label {
                objectName: "bookDetailsDescription"
                width: parent.width
                visible: text.length > 0
                text: page.d.description || ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                lineHeight: 1.15
                font.pixelSize: page.theme.body
                color: page.theme.fg
            }
        }
    }

    footer: Rectangle {
        color: page.theme.bg
        height: bottom.implicitHeight + 20
        ColumnLayout {
            id: bottom
            x: Math.round((parent.width - width) / 2)
            y: 8
            width: Math.min(parent.width - 36, 640)
            spacing: 8
            Label {
                objectName: "bookDetailsMessage"
                Layout.fillWidth: true
                visible: text.length > 0
                text: page.d.missing === true ? qsTr("The book's file is missing.") : page.asked ? page.app.message : ""
                wrapMode: Text.Wrap
                font.pixelSize: page.theme.small
                color: page.theme.muted
            }
            Button {
                objectName: "bookDetailsOpen"
                Layout.fillWidth: true
                Layout.minimumHeight: page.theme.touch
                enabled: page.d.missing === false
                highlighted: enabled
                text: qsTr("Open")
                onClicked: {
                    page.asked = true
                    page.app.openBook(page.bookId)
                }
            }
        }
    }
}
