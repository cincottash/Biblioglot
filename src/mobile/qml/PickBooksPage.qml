// Add Books From Library, as on the desktop: the books that aren't in the collection yet, ticked in one list and added in
// one go (the owner's request, 2026-12-29). A search keeps what is ticked, and so do the two filters under it, Language and
// Status (the approved drawing of the same day).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Page {
    id: page
    objectName: "pickBooksPage"
    property MobileApp app
    property Theme theme
    property int collectionId: 0
    property string collectionName: ""
    signal closeRequested()

    property var picked: ({})        // book id -> true
    property int pickedCount: 0
    property string language: ""     // "es"; empty: all
    property string status: ""       // "notstarted", "reading", "finished"
    property var filters: app.pickFilters(collectionId)
    property var books: app.booksToPick(collectionId, "")
    readonly property int shownPicked: books.filter(function(b) { return picked[b.id] === true }).length
    readonly property bool searchTyped: search.text.trim().length > 0 || language !== "" || status !== ""

    function look() { books = app.booksToPick(collectionId, search.text, language, status) }
    function nameOf(list, key) {
        const found = (list || []).filter(function(f) { return f.key === key })
        return found.length > 0 ? found[0].name : ""
    }

    function pick(id, on) {
        const next = Object.assign({}, picked)
        if (on) next[id] = true
        else delete next[id]
        picked = next
        pickedCount = Object.keys(next).length
    }
    function pickAllShown(on) {
        const next = Object.assign({}, picked)
        for (const b of books) {
            if (on) next[b.id] = true
            else delete next[b.id]
        }
        picked = next
        pickedCount = Object.keys(next).length
    }
    // Android's Back: a search typed is cleared first, then the filters.
    function backInside() {
        if (search.text.length > 0) {
            search.clear()
            return true
        }
        if (language === "" && status === "") return false
        language = ""
        status = ""
        look()
        return true
    }
    // A sync brought or removed books meanwhile: the list as it is now. Unchanged, it stays where it was scrolled to.
    Connections {
        target: page.app
        function onLibraryChanged() {
            const filters = page.app.pickFilters(page.collectionId)
            if (JSON.stringify(filters) !== JSON.stringify(page.filters)) page.filters = filters
            const now = page.app.booksToPick(page.collectionId, search.text, page.language, page.status)
            if (JSON.stringify(now) !== JSON.stringify(page.books)) page.books = now
        }
    }

    background: Rectangle { color: page.theme.bg }
    header: Rectangle {
        height: 56
        color: page.theme.surface
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 4
            anchors.rightMargin: 16
            BarButton {
                objectName: "pickBooksCancel"
                text: qsTr("Cancel")
                theme: page.theme
                onClicked: page.closeRequested()
            }
            Label {
                objectName: "pickBooksHeading"
                Layout.fillWidth: true
                text: qsTr("Add Books to “%1”").arg(page.collectionName)
                font.pixelSize: page.theme.title
                font.weight: Font.DemiBold
                color: page.theme.fg
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 13
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.theme.line }
    }

    component Tick: Rectangle {
        property int part: 0   // 0 off, 1 some of them, 2 on
        implicitWidth: 24
        implicitHeight: 24
        radius: 7
        color: part > 0 ? page.theme.accent : "transparent"
        border.width: 2
        border.color: part > 0 ? page.theme.accent : page.theme.muted
        Icon { anchors.centerIn: parent; width: 20; height: 20; visible: parent.part === 2; name: "check"; color: page.theme.accentText }
        Rectangle { anchors.centerIn: parent; width: 10; height: 2; radius: 1; visible: parent.part === 1; color: page.theme.accentText }
    }

    // A filter: its name, or what is chosen in it (then filled in the accent color), and the menu it opens.
    component Filter: Button {
        id: filter
        property string title
        property string every            // "All Languages"
        property string chosen: ""      // a key
        property var choices: []
        signal picked(string key)
        readonly property bool on: chosen !== ""
        visible: choices.length > 1 || on
        implicitHeight: 40
        leftPadding: 16
        rightPadding: 12
        text: on ? page.nameOf(choices, chosen) : title
        font.pixelSize: page.theme.body
        Accessible.name: on ? title + ": " + text : title
        contentItem: RowLayout {
            spacing: 6
            Label {
                Layout.fillWidth: true
                text: filter.text
                font: filter.font
                elide: Text.ElideRight
                color: filter.on ? page.theme.accentText : page.theme.fg
            }
            Icon { Layout.preferredWidth: 16; Layout.preferredHeight: 16; name: "chevronDown"; color: filter.on ? page.theme.accentText : page.theme.muted }
        }
        background: Rectangle {
            radius: height / 2
            color: filter.on ? page.theme.accent : filter.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent"
            border.color: filter.on ? page.theme.accent : page.theme.line
        }
        onClicked: menu.popup(filter, 0, filter.height + 4)
        Menu {
            id: menu
            objectName: filter.objectName + "Menu"
            MenuItem {
                objectName: filter.objectName + "-all"
                text: filter.every
                checkable: true
                checked: !filter.on
                onTriggered: filter.picked("")
            }
            Repeater {
                model: filter.choices
                delegate: MenuItem {
                    required property var modelData
                    objectName: filter.objectName + "-" + modelData.key
                    text: modelData.name + " · " + modelData.count
                    checkable: true
                    checked: filter.chosen === modelData.key
                    onTriggered: filter.picked(modelData.key)
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        // The search and the filters: one under the other, or beside each other on a phone held sideways, where every line
        // takes a book off the list.
        GridLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.topMargin: 12
            columns: page.width > page.height ? 2 : 1
            columnSpacing: 12
            rowSpacing: 10
            TextField {
                id: search
                objectName: "pickBooksSearch"
                Layout.fillWidth: true
                Layout.minimumWidth: 160
                placeholderText: qsTr("Search Title or Author")
                inputMethodHints: Qt.ImhNoPredictiveText
                color: page.theme.fg
                onTextChanged: page.look()
                background: Rectangle {
                    implicitHeight: 44
                    radius: 12
                    color: page.theme.surface
                    border.color: search.activeFocus ? page.theme.accent : page.theme.line
                }
            }
            RowLayout {
                Layout.maximumWidth: implicitWidth
                Layout.fillWidth: true
                spacing: 8
                visible: languageFilter.visible || statusFilter.visible
                Filter {
                    id: languageFilter
                    objectName: "pickLanguage"
                    Layout.maximumWidth: implicitWidth
                    Layout.fillWidth: true
                    title: qsTr("Language")
                    every: qsTr("All Languages")
                    choices: page.filters.languages || []
                    chosen: page.language
                    onPicked: (key) => { page.language = key; page.look() }
                }
                Filter {
                    id: statusFilter
                    objectName: "pickStatus"
                    Layout.maximumWidth: implicitWidth
                    Layout.fillWidth: true
                    title: qsTr("Status")
                    every: qsTr("Any Status")
                    choices: page.filters.statuses || []
                    chosen: page.status
                    onPicked: (key) => { page.status = key; page.look() }
                }
            }
        }
        ItemDelegate {
            id: all
            objectName: "pickBooksAll"
            readonly property bool every: page.books.length > 0 && page.shownPicked === page.books.length
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            visible: page.books.length > 0
            leftPadding: 16
            rightPadding: 16
            text: page.searchTyped ? (page.books.length === 1 ? qsTr("Select the 1 Match") : qsTr("Select All %1 Matches").arg(page.books.length))
                                   : (page.books.length === 1 ? qsTr("Select the 1 Book") : qsTr("Select All %1 Books").arg(page.books.length))
            contentItem: RowLayout {
                spacing: 14
                Tick { part: all.every ? 2 : page.shownPicked > 0 ? 1 : 0 }
                Label { Layout.fillWidth: true; text: all.text; elide: Text.ElideRight; font.pixelSize: page.theme.body; color: page.theme.fg }
            }
            background: Rectangle { color: all.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent" }
            onClicked: page.pickAllShown(!all.every)
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.theme.line }
        }
        ListView {
            id: list
            objectName: "pickBooksList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: page.books
            onModelChanged: positionViewAtBeginning()   // a new search starts at its top
            delegate: ItemDelegate {
                id: row
                required property var modelData
                readonly property bool on: page.picked[modelData.id] === true
                objectName: "pickBook-" + modelData.title
                width: ListView.view.width
                height: 72
                leftPadding: 16
                rightPadding: 16
                Accessible.name: modelData.title
                Accessible.checkable: true
                Accessible.checked: on
                contentItem: RowLayout {
                    spacing: 14
                    Tick { part: row.on ? 2 : 0 }
                    Rectangle {
                        Layout.preferredWidth: 36
                        Layout.preferredHeight: 54
                        radius: 3
                        clip: true
                        color: Qt.hsla((row.modelData.title.length * 37 % 360) / 360, 0.35, page.theme.dark ? 0.3 : 0.7, 1)
                        Image {
                            anchors.fill: parent
                            visible: row.modelData.hasCover
                            source: row.modelData.hasCover ? "image://covers/" + row.modelData.id : ""
                            asynchronous: true
                            fillMode: Image.PreserveAspectFit
                            sourceSize.height: 108
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { Layout.fillWidth: true; text: row.modelData.title; elide: Text.ElideRight; font.pixelSize: page.theme.body; font.weight: Font.DemiBold; color: page.theme.fg }
                        Label { Layout.fillWidth: true; visible: text.length > 0; text: row.modelData.author; elide: Text.ElideRight; font.pixelSize: page.theme.small; color: page.theme.muted }
                    }
                }
                background: Rectangle {
                    color: row.on ? Qt.rgba(page.theme.accent.r, page.theme.accent.g, page.theme.accent.b, 0.18)
                           : row.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent"
                }
                onClicked: page.pick(modelData.id, !row.on)
            }
            Label {
                objectName: "pickBooksEmpty"
                anchors.fill: parent
                anchors.margins: 32
                visible: page.books.length === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                font.pixelSize: page.theme.body
                color: page.theme.muted
                text: page.searchTyped ? qsTr("No Books Match") : qsTr("Every book in the library is in this collection already.")
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: bottomRow.implicitHeight + 20
            color: page.theme.surface
            Rectangle { width: parent.width; height: 1; color: page.theme.line }
            RowLayout {
                id: bottomRow
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 12
                // Ticked, but not among those a search shows: said, so none is added by surprise.
                Label {
                    objectName: "pickBooksCount"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    font.pixelSize: page.theme.small
                    color: page.theme.muted
                    text: page.pickedCount === 0 ? qsTr("No books selected")
                          : (page.pickedCount === 1 ? qsTr("1 book selected") : qsTr("%1 books selected").arg(page.pickedCount))
                            + (page.pickedCount > page.shownPicked ? " · " + qsTr("%1 not shown").arg(page.pickedCount - page.shownPicked) : "")
                }
                Button {
                    objectName: "pickBooksAdd"
                    highlighted: true
                    enabled: page.pickedCount > 0
                    implicitHeight: page.theme.touch
                    leftPadding: 20
                    rightPadding: 20
                    text: page.pickedCount === 0 ? qsTr("Add Books") : page.pickedCount === 1 ? qsTr("Add 1 Book") : qsTr("Add %1 Books").arg(page.pickedCount)
                    onClicked: {
                        page.app.addBooksToCollection(page.collectionId, Object.keys(page.picked).map(Number))
                        page.closeRequested()
                    }
                }
            }
        }
    }
}
