// The library (as on the desktop): the books on this phone, as covers or a list; Search Title or Author; filters
// (Reading, Finished, Not Started, a language, a collection); the order; Continue Reading. Add Book picks a book
// (EPUB, Kindle, FB2, comics and more); tap a book to read it; press and hold for its menu (collections, Mark as
// Finished, Move Book for the Custom order, Locate File for one that is gone, Remove). Its other part, Audiobooks
// (AudiobookList), has the audiobooks on this phone.
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import FreeReaderMobile

Page {
    id: page
    property MobileApp app
    property Theme theme
    signal settingsRequested()
    signal wordsRequested(int tab)   // 0 Practice, 1 Word List, 2 Translate
    signal speakRequested()
    signal statisticsRequested()
    signal guideRequested()
    signal audioRequested()   // the audiobook's page
    signal pickBooksRequested(int collectionId, string name)   // Add Books From Library
    signal detailsRequested(int bookId)

    background: Rectangle { color: page.theme.bg }
    // The library's two parts, Books and Audiobooks (the owner's request, 2026-12-28: "I kind of want the audiobooks
    // separated from the non-audiobooks").
    property bool audioSide: false
    function showSide(audio) {
        page.movingBookId = 0
        page.closeSearch()
        page.audioSide = audio
    }
    function closeSearch() {
        page.app.librarySearch = ""
        page.app.audio.search = ""
        page.searching = false
        libSearch.focus = false
    }
    // Search Title or Author open (the header's search button).
    property bool searching: false

    // Android's Back on the library (Main.goBack): a title search typed is cleared first; then the app may close.
    function backInside() {
        if (page.movingBookId > 0) {   // Move Book: Back cancels it
            page.movingBookId = 0
            return true
        }
        if ((page.app.librarySearch || "").length > 0 || page.app.audio.search.length > 0 || page.searching) {
            page.closeSearch()
            return true
        }
        if (page.audioSide) {   // the books are the library's first page
            page.showSide(false)
            return true
        }
        return false
    }

    Dialog {
        id: aboutDialog
        objectName: "aboutDialog"
        anchors.centerIn: parent
        width: page.width - 48
        modal: true
        title: qsTr("About Biblioglot")
        ColumnLayout {
            width: parent.width
            spacing: 8
            Label {
                objectName: "aboutText"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: page.theme.fg
                text: qsTr("Biblioglot %1\nAn e-book reader for DRM-free books.\n\nCopyright (C) 2026 cincottash\nLicensed under the GNU General Public License v3.0.").arg(page.app.version)
            }
            Button { Layout.fillWidth: true; flat: true; text: qsTr("Privacy Policy"); onClicked: page.app.openLink("https://cincottash.github.io/Biblioglot/privacy.html") }
            Button { Layout.fillWidth: true; flat: true; text: qsTr("Report a Problem"); onClicked: page.app.openLink("https://github.com/cincottash/Biblioglot/issues/new") }
        }
        standardButtons: Dialog.Close
    }

    // The filter's name ("All Books", "Reading", "Spanish", a collection's name).
    readonly property string filterName: {
        const list = page.app ? page.app.libraryFilters : []
        for (let i = 0; i < list.length; ++i) if (list[i].key === page.app.libraryFilter) return list[i].name
        return qsTr("All Books")
    }
    // The collection that shows, 0 for another filter.
    readonly property int shownCollection: page.app && page.app.libraryFilter.startsWith("collection:") ? parseInt(page.app.libraryFilter.substring(11)) : 0

    header: Rectangle {
        height: 56
        color: page.theme.surface
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 4
            Label {
                text: "Biblioglot"
                font.pixelSize: page.theme.title
                font.weight: Font.DemiBold
                color: page.theme.fg
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
            // A calmer library (the owner's choice, 2026-12-16, option B of the mock-ups): Search Title or Author behind
            // this button; Search All Books, the latest bookmark and covers or list in the menu.
            IconButton {
                id: searchButton
                objectName: "librarySearchButton"
                theme: page.theme
                iconName: "search"
                text: qsTr("Search Title or Author")
                visible: page.audioSide ? page.app.audio.count > 0 : page.app.bookCount > 0
                iconColor: page.searching ? page.theme.accent : page.theme.fg
                onClicked: {
                    if (page.searching) {
                        page.closeSearch()
                    } else {
                        page.searching = true
                        libSearch.forceActiveFocus()
                    }
                }
            }
            // With books, Practice, the Word List and Translate are behind Practice in the Continue Reading card; with
            // none (words synced from another device), this way to them.
            ToolButton {
                id: wordsButton
                objectName: "wordsButton"
                visible: page.app.bookCount === 0
                text: qsTr("Words")
                font.pixelSize: page.theme.body
                implicitHeight: page.theme.touch
                contentItem: Label { text: wordsButton.text; color: page.theme.accent; font: wordsButton.font; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                background: Item {}
                onClicked: page.wordsRequested(0)
            }
            // Settings, Statistics, Getting Started, About.
            IconButton {
                id: moreButton
                objectName: "moreButton"
                theme: page.theme
                iconName: "more"
                filled: true
                text: qsTr("More")
                onClicked: moreMenu.popup(moreButton, 0, moreButton.height)
            }
            Menu {
                id: moreMenu
                objectName: "moreMenu"
                MenuItem {
                    objectName: "menuPickBooks"
                    text: qsTr("Add Books From Library…")
                    visible: page.shownCollection > 0 && !page.audioSide
                    height: visible ? implicitHeight : 0
                    onTriggered: page.pickBooksRequested(page.shownCollection, page.filterName)
                }
                MenuItem {
                    objectName: "searchAllButton"
                    text: qsTr("Search All Books")
                    visible: page.app.bookCount > 0
                    height: visible ? implicitHeight : 0
                    onTriggered: searchAll.open()
                }
                // Go to Latest Bookmark (as on the desktop's library): the bookmark added last, in any book.
                MenuItem {
                    objectName: "latestBookmarkButton"
                    text: qsTr("Go to Latest Bookmark")
                    visible: page.app.bookCount > 0
                    height: visible ? implicitHeight : 0
                    onTriggered: page.app.goToLatestBookmark()
                }
                MenuItem {
                    objectName: "libraryViewButton"
                    text: page.app.libraryList ? qsTr("Show Covers") : qsTr("Show List")
                    visible: page.app.bookCount > 0 && !page.audioSide
                    height: visible ? implicitHeight : 0
                    onTriggered: page.app.libraryList = !page.app.libraryList
                }
                MenuSeparator { visible: page.app.bookCount > 0; height: visible ? implicitHeight : 0 }
                MenuItem { objectName: "menuSettings"; text: qsTr("Settings"); onTriggered: page.settingsRequested() }
                MenuItem { objectName: "menuStatistics"; text: qsTr("Statistics"); onTriggered: page.statisticsRequested() }
                MenuItem { objectName: "menuGuide"; text: qsTr("Getting Started"); onTriggered: page.guideRequested() }
                MenuItem { objectName: "menuAbout"; text: qsTr("About Biblioglot"); onTriggered: aboutDialog.open() }
            }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.theme.line }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        visible: page.app.bookCount > 0 || page.audioSide

        // Search Title or Author: opened by the search button (or while a search is typed).
        RowLayout {
            objectName: "librarySearchRow"
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 8
            Layout.topMargin: 8
            visible: page.searching || libSearch.text.length > 0
            spacing: 4
            TextField {
                id: libSearch
                objectName: "librarySearch"
                Layout.fillWidth: true
                placeholderText: qsTr("Search Title or Author")
                inputMethodHints: Qt.ImhNoPredictiveText
                color: page.theme.fg
                text: page.audioSide ? page.app.audio.search : page.app.librarySearch
                onTextEdited: {
                    if (page.audioSide) page.app.audio.search = text
                    else page.app.librarySearch = text
                }
                background: Rectangle {
                    implicitHeight: 44
                    radius: 12
                    color: page.theme.surface
                    border.color: libSearch.activeFocus ? page.theme.accent : page.theme.line
                }
            }
            IconButton {
                objectName: "librarySearchClose"
                theme: page.theme
                iconName: "close"
                text: qsTr("Close Search")
                onClicked: page.closeSearch()
            }
        }

        // Move Book (the book's menu): the next tap on a book puts the one moved in front of it.
        Rectangle {
            objectName: "moveBanner"
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.topMargin: 4
            visible: page.movingBookId > 0
            implicitHeight: moveRow.implicitHeight + 12
            radius: 8
            color: page.theme.surface
            border.color: page.theme.accent
            RowLayout {
                id: moveRow
                anchors.fill: parent
                anchors.margins: 6
                anchors.leftMargin: 12
                spacing: 4
                Label {
                    objectName: "moveText"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Tap a book: “%1” goes in front of it.").arg(page.movingBookTitle)
                    font.pixelSize: page.theme.small
                    color: page.theme.fg
                }
                Button {
                    objectName: "moveToEnd"
                    flat: true
                    font.pixelSize: page.theme.small
                    text: qsTr("To the End")
                    onClicked: page.finishMove(page.app.lastShownBook(), true)
                }
                Button {
                    objectName: "moveCancel"
                    flat: true
                    font.pixelSize: page.theme.small
                    text: qsTr("Cancel")
                    onClicked: page.movingBookId = 0
                }
            }
        }

        AudiobookList {
            objectName: "audiobookPane"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.audioSide
            app: page.app
            theme: page.theme
            onBooksRequested: page.showSide(false)
            onOpenRequested: (id) => { if (page.app.audio.open(id)) page.audioRequested() }
        }

        // Continue Reading (the book read last that isn't finished: its cover, title, how far, Continue) and Practice,
        // which opens Flashcards, the Word List or Translate without a book (the owner's choice, 2026-12-16: option B
        // of the mock-ups, "the practice button should still say practice except open all the practice menus to pick
        // from").
        //
        // The card and the Library line scroll away with the books (the owner's request, 2026-12-20: "the continue
        // reading ... stays there as if it's pinned to the top, and it only lets me see like a few books at a time ...
        // It should move out of the way as I scroll down. That should be a general rule"). The covers (or the list)
        // fill this area; their header is an empty space as tall as the card and the line, which lie over it and follow
        // it as the books move (as the Word List's search and filters: WordsPage).
        Item {
            id: bookArea
            objectName: "bookArea"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !page.audioSide
            clip: true   // the card scrolls away under the header, not over it (2026-12-21)
        ColumnLayout {
            id: libraryTop
            objectName: "libraryTop"
            width: parent.width
            z: 2
            spacing: 0
            readonly property Flickable view: page.app.libraryList ? list : grid
            y: page.app.shownBookCount > 0 ? view.originY - view.contentY : 0
        LibrarySwitch {
            objectName: "librarySwitch"
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.topMargin: 14
            visible: page.movingBookId <= 0
            theme: page.theme
            onChosen: (audio) => { if (audio) page.showSide(true) }
        }
        Rectangle {
            id: continueCard
            objectName: "continueBar"
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.topMargin: 12
            visible: page.app.librarySearch.length === 0 && page.movingBookId <= 0
            readonly property bool reading: (page.app.continueReading.id || 0) > 0 && page.app.libraryFilter === "all"
            implicitHeight: cardColumn.implicitHeight + 32
            radius: 20
            color: page.theme.surface
            ColumnLayout {
                id: cardColumn
                anchors.fill: parent
                anchors.margins: 16
                spacing: 14
                RowLayout {
                    visible: continueCard.reading
                    Layout.fillWidth: true
                    spacing: 14
                    Rectangle {
                        objectName: "continueCover"
                        Layout.preferredWidth: 64
                        Layout.preferredHeight: 96
                        radius: 6
                        clip: true
                        color: Qt.hsla(((page.app.continueReading.title || "").length * 37 % 360) / 360, 0.35, page.theme.dark ? 0.3 : 0.7, 1)
                        Image {
                            anchors.fill: parent
                            visible: page.app.continueReading.hasCover === true
                            source: visible ? "image://covers/" + page.app.continueReading.id : ""
                            asynchronous: true
                            fillMode: Image.PreserveAspectCrop
                            sourceSize.height: 200
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 5
                        Label { text: qsTr("Continue Reading"); font.pixelSize: page.theme.px(12); color: page.theme.muted }
                        Label {
                            objectName: "continueTitle"
                            Layout.fillWidth: true
                            text: page.app.continueReading.title || ""
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            font.pixelSize: page.theme.body + 1
                            font.weight: Font.DemiBold
                            color: page.theme.fg
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.topMargin: 3
                            implicitHeight: 4
                            radius: 2
                            color: page.theme.line
                            Rectangle {
                                width: parent.width * Math.max(0, Math.min(1, page.app.continueReading.progress || 0))
                                height: parent.height
                                radius: 2
                                color: page.theme.accent
                            }
                        }
                        Label {
                            objectName: "continuePlace"
                            Layout.fillWidth: true
                            text: [page.app.continueReading.page || "", page.app.continueReading.percent || ""].filter((s) => s.length > 0).join(" · ")
                            elide: Text.ElideRight
                            font.pixelSize: page.theme.px(12)
                            color: page.theme.muted
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Button {
                        id: continueButton
                        objectName: "continueButton"
                        visible: continueCard.reading
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        implicitHeight: 46
                        text: qsTr("Continue")
                        font.pixelSize: page.theme.body
                        font.weight: Font.Medium
                        contentItem: Label { text: continueButton.text; font: continueButton.font; color: page.theme.accentText; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight }
                        background: Rectangle { radius: 23; color: page.theme.accent; opacity: continueButton.down ? 0.85 : 1 }
                        onClicked: page.app.openBook(page.app.continueReading.id)
                    }
                    Button {
                        id: practiceButton
                        objectName: "libraryPractice"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        implicitHeight: 46
                        text: qsTr("Practice")
                        font.pixelSize: page.theme.body
                        font.weight: Font.Medium
                        contentItem: Item {
                            implicitWidth: practiceFace.implicitWidth
                            implicitHeight: practiceFace.implicitHeight
                            Row {
                                id: practiceFace
                                anchors.centerIn: parent
                                spacing: 8
                                Icon { anchors.verticalCenter: parent.verticalCenter; width: 18; height: 18; name: "cards"; color: page.theme.accent }
                                Label {
                                    objectName: "libraryPracticeText"
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: practiceButton.text
                                    font: practiceButton.font
                                    color: page.theme.fg
                                }
                            }
                        }
                        background: Rectangle {
                            radius: 23
                            color: practiceMenu.visible ? Qt.rgba(page.theme.accent.r, page.theme.accent.g, page.theme.accent.b, 0.12) : "transparent"
                            border.color: practiceMenu.visible ? page.theme.accent : page.theme.line
                        }
                        onClicked: practiceMenu.popup(practiceButton, practiceButton.width - practiceMenu.width, practiceButton.height + 6)
                    }
                }
            }
            // Flashcards (with how many are due), the Word List, Translate: the Words screen at that section.
            Menu {
                id: practiceMenu
                objectName: "libraryPracticeMenu"
                width: Math.min(page.width - 32, 260)
                MenuItem {
                    objectName: "libraryFlashcards"
                    text: qsTr("Flashcards")
                    icon.source: ""
                    leftPadding: 14
                    contentItem: RowLayout {
                        spacing: 12
                        Icon { Layout.preferredWidth: 20; Layout.preferredHeight: 20; name: "cards"; color: page.theme.accent }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Label { text: qsTr("Flashcards"); color: page.theme.fg; font.pixelSize: page.theme.body }
                            Label {
                                objectName: "libraryFlashcardsDue"
                                readonly property int due: page.app && page.app.practice ? (page.app.practice.cards || 0) : 0
                                text: due === 1 ? qsTr("1 card to practice") : qsTr("%1 cards to practice").arg(due)
                                color: page.theme.muted
                                font.pixelSize: page.theme.px(12)
                            }
                        }
                    }
                    onTriggered: page.wordsRequested(0)
                }
                MenuItem {
                    objectName: "libraryWordList"
                    text: qsTr("Word List")
                    leftPadding: 14
                    contentItem: RowLayout {
                        spacing: 12
                        Icon { Layout.preferredWidth: 20; Layout.preferredHeight: 20; name: "list"; color: page.theme.accent }
                        Label { Layout.fillWidth: true; text: qsTr("Word List"); color: page.theme.fg; font.pixelSize: page.theme.body }
                    }
                    onTriggered: page.wordsRequested(1)
                }
                MenuItem {
                    objectName: "libraryTranslate"
                    text: qsTr("Translate")
                    leftPadding: 14
                    contentItem: RowLayout {
                        spacing: 12
                        Icon { Layout.preferredWidth: 20; Layout.preferredHeight: 20; name: "translate"; color: page.theme.accent }
                        Label { Layout.fillWidth: true; text: qsTr("Translate"); color: page.theme.fg; font.pixelSize: page.theme.body }
                    }
                    onTriggered: page.wordsRequested(2)
                }
                MenuItem {
                    objectName: "librarySpeak"
                    text: qsTr("Speak")
                    leftPadding: 14
                    contentItem: RowLayout {
                        spacing: 12
                        Icon { Layout.preferredWidth: 20; Layout.preferredHeight: 20; name: "mic"; color: page.theme.accent }
                        Label { Layout.fillWidth: true; text: qsTr("Speak"); color: page.theme.fg; font.pixelSize: page.theme.body }
                    }
                    onTriggered: page.speakRequested()
                }
            }
        }

        // "Library", then the filter and the order on one line (they were a row of boxes: the owner's report,
        // 2026-12-16, "very busy"): each opens its choices.
        RowLayout {
            id: libraryLine
            objectName: "libraryLine"
            Layout.fillWidth: true
            Layout.leftMargin: 18
            Layout.rightMargin: 10
            Layout.topMargin: 14
            spacing: 2
            // What the filter and the order share, from the screen's width (never from this row's: too long a word made
            // the row wider, and the row then let the word be longer still).
            readonly property real room: page.width - 18 - 10 - libraryWord.implicitWidth - 38
            // Both in one size: smaller when they have no room side by side.
            readonly property real wordRoom: room - 20 - filterButton.leftPadding - filterButton.rightPadding - sortButton.leftPadding - sortButton.rightPadding
            readonly property int wordPx: Math.max(12, Math.floor(page.theme.small * Math.min(1, wordRoom / Math.max(1, lineWords.advanceWidth(page.filterName) + lineWords.advanceWidth(sortButton.sortName)))))
            FontMetrics { id: lineWords; font.family: Qt.application.font.family; font.pixelSize: page.theme.small }
            Label {
                id: libraryWord
                text: qsTr("Library")
                font.pixelSize: page.theme.body + 2
                font.weight: Font.DemiBold
                color: page.theme.fg
                Layout.rightMargin: 8
            }
            Item { Layout.fillWidth: true }
            // The filter (the phone's fonts lack ▾: chevrons are drawn, 2026-11-29).
            ToolButton {
                id: filterButton
                objectName: "filterButton"
                Layout.maximumWidth: Math.max(60, libraryLine.room / 2, libraryLine.room - sortButton.implicitWidth)
                implicitHeight: page.theme.touch
                font.pixelSize: libraryLine.wordPx
                text: page.filterName
                contentItem: Label {
                    id: filterText
                    objectName: "filterText"
                    text: page.filterName
                    font: filterButton.font
                    elide: Text.ElideRight
                    color: page.theme.muted
                    verticalAlignment: Text.AlignVCenter
                }
                background: Item {}
                onClicked: filters.open()
            }
            Label { text: "·"; color: page.theme.muted; font.pixelSize: page.theme.small }
            ToolButton {
                id: sortButton
                objectName: "librarySort"
                Layout.maximumWidth: Math.max(80, libraryLine.room / 2, libraryLine.room - filterButton.implicitWidth)
                implicitHeight: page.theme.touch
                font.pixelSize: libraryLine.wordPx
                readonly property string sortName: {
                    const list = page.app ? page.app.librarySorts() : []
                    for (let i = 0; i < list.length; ++i) if (list[i].key === page.app.librarySort) return list[i].name
                    return ""
                }
                text: sortName
                contentItem: RowLayout {
                    spacing: 4
                    Label {
                        objectName: "librarySortText"
                        Layout.fillWidth: true
                        Layout.maximumWidth: implicitWidth
                        text: sortButton.sortName
                        font: sortButton.font
                        elide: Text.ElideRight
                        color: page.theme.muted
                    }
                    Icon { name: "chevronDown"; color: page.theme.muted; Layout.preferredWidth: 16; Layout.preferredHeight: 16 }
                }
                background: Item {}
                onClicked: sortMenu.popup(sortButton, sortButton.width - sortMenu.width, sortButton.height)
            }
            // The orders; the order the other way round (saying which way it is, as on the desktop); Reset Order for
            // Custom (back to Recently Read, the order arranged forgotten).
            Menu {
                id: sortMenu
                objectName: "librarySortMenu"
                Repeater {
                    model: page.app ? page.app.librarySorts() : []
                    delegate: MenuItem {
                        required property var modelData
                        objectName: "sort-" + modelData.key
                        text: modelData.name
                        checkable: true
                        checked: page.app.librarySort === modelData.key
                        onTriggered: page.app.librarySort = modelData.key
                    }
                }
                MenuSeparator {}
                MenuItem {
                    objectName: "librarySortOrder"
                    readonly property bool offered: page.app.librarySort !== "custom"   // (in the menu when it opens)
                    visible: offered
                    height: offered ? implicitHeight : 0
                    text: page.app ? qsTr("Order: %1").arg(page.app.librarySortOrder) : ""
                    onTriggered: page.app.librarySortReversed = !page.app.librarySortReversed
                }
                MenuItem {
                    objectName: "resetOrder"
                    readonly property bool offered: page.app.librarySort === "custom"
                    visible: offered
                    height: offered ? implicitHeight : 0
                    text: qsTr("Reset Order")
                    onTriggered: resetOrderDialog.open()
                }
            }
        }

            Item { Layout.fillWidth: true; Layout.preferredHeight: 12 }   // the room above the first books
        }

        // The covers.
        GridView {
            id: grid
            objectName: "libraryGrid"
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            anchors.bottomMargin: 12
            header: Item {
                width: grid.width
                height: libraryTop.height
            }
            // The header grows after the start (the Continue Reading card fills in), upwards: a list at its top goes
            // along, else the app would open below the card.
            property bool atTop: true
            onContentYChanged: atTop = contentY <= originY + 1
            onOriginYChanged: if (atTop && !moving) Qt.callLater(grid.positionViewAtBeginning)
            clip: true
            visible: !page.app.libraryList && page.app.shownBookCount > 0
            model: page.app.books
            cacheBuffer: Math.max(0, Math.round(height))   // a screen of rows made ahead, above and below: none built mid-flick
            readonly property int columns: Math.max(2, Math.floor(width / 150))
            cellWidth: Math.floor(width / columns)
            cellHeight: cellWidth * 1.5 + 64
            PullRefresh {
                objectName: "gridPullRefresh"
                view: grid
                theme: page.theme
                busy: page.app.sync.running === true
                onRefresh: page.app.refreshNow()
            }
            delegate: Item {
                id: tile
                required property int bookId
                required property string title
                required property string author
                required property double progress
                required property bool hasCover
                required property bool finished
                required property bool missing
                required property string onDrive
                width: grid.cellWidth
                height: grid.cellHeight
                Column {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 6
                    Rectangle {
                        width: parent.width
                        height: width * 1.5
                        radius: 4
                        color: Qt.hsla((tile.title.length * 37 % 360) / 360, 0.35, page.theme.dark ? 0.3 : 0.7, 1)
                        border.color: page.theme.line
                        clip: true
                        opacity: tile.missing || tile.bookId === page.movingBookId ? 0.45 : tile.onDrive.length > 0 ? 0.6 : 1
                        Image {
                            anchors.fill: parent
                            visible: tile.hasCover
                            source: tile.hasCover ? "image://covers/" + tile.bookId : ""
                            asynchronous: true   // read and scaled off the screen's thread: the grid keeps moving
                            fillMode: Image.PreserveAspectFit
                            sourceSize.height: 400
                        }
                        Label {
                            visible: !tile.hasCover
                            anchors.fill: parent
                            anchors.margins: 12
                            text: tile.title
                            wrapMode: Text.Wrap
                            font.family: page.theme.serif
                            font.pixelSize: 16   // a cover, as its picture would be: not the phone's font size
                            fontSizeMode: Text.Fit   // a long title whole
                            minimumPixelSize: 9
                            elide: Text.ElideRight
                            color: page.theme.fg
                        }
                    }
                    Label {
                        width: parent.width
                        text: tile.title
                        elide: Text.ElideRight
                        font.pixelSize: page.theme.small
                        font.weight: Font.DemiBold
                        color: page.theme.fg
                    }
                    Label {
                        width: parent.width
                        text: tile.missing ? qsTr("File Not Found")
                              : tile.onDrive.length > 0 ? tile.onDrive
                              : tile.finished ? qsTr("Finished") + (tile.author ? "  ·  " + tile.author : "")
                              : tile.progress > 0.0005 ? Math.round(tile.progress * 100) + " %  ·  " + tile.author : tile.author
                        elide: Text.ElideRight
                        font.pixelSize: page.theme.px(12)
                        color: tile.missing ? "#C0392B" : tile.onDrive.length > 0 ? page.theme.accent : page.theme.muted
                    }
                }
                TapHandler {
                    onTapped: page.movingBookId > 0 ? page.finishMove(tile.bookId, false)
                              : tile.missing ? page.showMenu(tile.bookId, tile.title) : page.app.openBook(tile.bookId)
                    onLongPressed: page.showMenu(tile.bookId, tile.title)
                }
            }
        }

        // The list.
        ListView {
            id: list
            objectName: "libraryList"
            anchors.fill: parent
            header: Item {
                width: list.width
                height: libraryTop.height
            }
            property bool atTop: true   // as the covers do
            onContentYChanged: atTop = contentY <= originY + 1
            onOriginYChanged: if (atTop && !moving) Qt.callLater(list.positionViewAtBeginning)
            clip: true
            visible: page.app.libraryList && page.app.shownBookCount > 0
            model: page.app.books
            PullRefresh {
                objectName: "listPullRefresh"
                view: list
                theme: page.theme
                busy: page.app.sync.running === true
                onRefresh: page.app.refreshNow()
            }
            delegate: ItemDelegate {
                id: row
                required property int bookId
                required property string title
                required property string author
                required property double progress
                required property bool hasCover
                required property bool finished
                required property bool missing
                required property string language
                required property string onDrive
                width: ListView.view.width
                height: 76
                contentItem: RowLayout {
                    spacing: 12
                    Rectangle {
                        Layout.preferredWidth: 40
                        Layout.preferredHeight: 60
                        radius: 3
                        color: Qt.hsla((row.title.length * 37 % 360) / 360, 0.35, page.theme.dark ? 0.3 : 0.7, 1)
                        border.color: page.theme.line
                        clip: true
                        opacity: row.missing || row.bookId === page.movingBookId ? 0.45 : row.onDrive.length > 0 ? 0.6 : 1
                        Image {
                            anchors.fill: parent
                            visible: row.hasCover
                            source: row.hasCover ? "image://covers/" + row.bookId : ""
                            asynchronous: true
                            fillMode: Image.PreserveAspectFit
                            sourceSize.height: 120
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { Layout.fillWidth: true; text: row.title; elide: Text.ElideRight; font.pixelSize: page.theme.body; font.weight: Font.DemiBold; color: page.theme.fg }
                        Label { Layout.fillWidth: true; text: row.author; elide: Text.ElideRight; font.pixelSize: page.theme.small; color: page.theme.muted }
                        Label {
                            Layout.fillWidth: true
                            text: row.missing ? qsTr("File Not Found") : row.onDrive.length > 0 ? row.onDrive
                                  : row.finished ? qsTr("Finished")
                                  : row.progress > 0.0005 ? Math.round(row.progress * 100) + " %" : qsTr("Not Started")
                            font.pixelSize: page.theme.px(12)
                            color: row.missing ? "#C0392B" : row.onDrive.length > 0 ? page.theme.accent : page.theme.muted
                        }
                    }
                }
                background: Rectangle { color: row.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent" }
                onClicked: page.movingBookId > 0 ? page.finishMove(row.bookId, false)
                           : row.missing ? page.showMenu(row.bookId, row.title) : page.app.openBook(row.bookId)
                onPressAndHold: page.showMenu(row.bookId, row.title)
            }
        }

        Column {
            id: nothingShown
            // A new collection: the way to its books is right there.
            readonly property bool newCollection: page.shownCollection > 0 && page.app.librarySearch.length === 0
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 32
            anchors.topMargin: libraryTop.height + 32
            visible: page.app.shownBookCount === 0
            spacing: 16
            Label {
                objectName: "noBooksMatch"
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: nothingShown.newCollection ? qsTr("No books in this collection yet.") : qsTr("No Books Match")
                font.pixelSize: page.theme.body
                color: page.theme.muted
            }
            Button {
                objectName: "emptyPickBooks"
                anchors.horizontalCenter: parent.horizontalCenter
                visible: nothingShown.newCollection
                highlighted: true
                leftPadding: 20
                rightPadding: 20
                text: qsTr("Add Books From Library…")
                onClicked: page.pickBooksRequested(page.shownCollection, page.filterName)
            }
        }
        }
    }

    LibrarySwitch {
        objectName: "emptySwitch"
        x: 16
        y: 14
        width: parent.width - 32
        visible: page.app.bookCount === 0 && !page.audioSide
        theme: page.theme
        onChosen: (audio) => { if (audio) page.showSide(true) }
    }
    Label {
        anchors.centerIn: parent
        width: parent.width - 64
        visible: page.app.bookCount === 0 && !page.audioSide
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: qsTr("No Books Yet") + "\n" + qsTr("Tap Add Book to choose a book on this phone (EPUB, MOBI, AZW3, FB2, comics, text and more). Books with DRM can't be opened.")
        font.pixelSize: page.theme.body
        color: page.theme.muted
    }

    // ---- a book's menu
    property int menuBookId: 0
    property string menuBookTitle: ""
    function showMenu(id, title) {
        menuBookId = id
        menuBookTitle = title
        bookMenu.missing = page.app.isMissing(id)
        bookMenu.finished = page.app.isFinished(id)
        bookMenu.started = page.app.isStarted(id)
        bookMenu.popup()
    }
    Menu {
        id: bookMenu
        objectName: "bookMenu"
        property bool missing: false
        property bool finished: false
        property bool started: false
        MenuItem { text: qsTr("Open"); visible: !bookMenu.missing; height: visible ? implicitHeight : 0; onTriggered: page.app.openBook(page.menuBookId) }
        MenuItem { objectName: "menuLocate"; text: qsTr("Locate File…"); visible: bookMenu.missing; height: visible ? implicitHeight : 0; onTriggered: locatePicker.open() }
        MenuItem { objectName: "menuCollections"; text: qsTr("Collections…"); onTriggered: collectionsDialog.open() }
        MenuItem { objectName: "menuDetails"; text: qsTr("Details"); onTriggered: page.detailsRequested(page.menuBookId) }
        MenuItem { objectName: "menuEditDetails"; text: qsTr("Edit Details…"); onTriggered: detailsDialog.openFor(page.menuBookId) }
        MenuItem {
            objectName: "menuFinished"
            text: bookMenu.finished ? qsTr("Mark as Not Finished") : qsTr("Mark as Finished")
            onTriggered: page.app.setFinished(page.menuBookId, !bookMenu.finished)
        }
        // Mark as Unread (the owner's request, 2026-12-04): for a book opened, read in or finished; asked first.
        MenuItem {
            objectName: "menuUnread"
            text: qsTr("Mark as Unread")
            visible: bookMenu.started
            height: visible ? implicitHeight : 0
            onTriggered: unreadDialog.open()
        }
        // Move Book (the Custom sort; the owner's request, 2026-12-09): then a tap on the book to put it in front of.
        MenuItem {
            objectName: "menuMove"
            text: qsTr("Move Book")
            onTriggered: {
                page.movingBookTitle = page.menuBookTitle
                page.movingBookId = page.menuBookId
            }
        }
        MenuItem { text: qsTr("Remove from Library"); onTriggered: removeDialog.open() }
    }

    // ---- Move Book and Reset Order (the Custom sort)
    property int movingBookId: 0
    property string movingBookTitle: ""
    function finishMove(anchor, after) {
        const id = movingBookId
        movingBookId = 0
        if (anchor > 0 && anchor !== id) page.app.moveBook(id, anchor, after)
    }
    Dialog {
        id: resetOrderDialog
        objectName: "resetOrderDialog"
        anchors.centerIn: parent
        width: page.width - 48
        modal: true
        title: qsTr("Reset Order")
        standardButtons: Dialog.Cancel | Dialog.Ok
        Label {
            text: qsTr("Put the books back in the default order (Recently Read)? The order arranged is forgotten.")
            wrapMode: Text.Wrap
            width: page.width - 96
        }
        onAccepted: page.app.resetLibraryOrder()
    }
    Dialog {
        id: unreadDialog
        objectName: "unreadDialog"
        anchors.centerIn: parent
        width: page.width - 48   // set: the wrapped text and the dialog's width no longer wait on each other
        modal: true
        title: qsTr("Mark “%1” as Unread?").arg(page.menuBookTitle)
        standardButtons: Dialog.Cancel | Dialog.Ok
        Label {
            text: qsTr("The place reached is forgotten, on your other devices too. Highlights, notes, bookmarks, words and reading time stay.")
            wrapMode: Text.Wrap
            width: page.width - 96
        }
        onAccepted: page.app.markUnread(page.menuBookId)
    }
    // Edit Details… (the owner's request, 2026-11-30): the title and author shown everywhere; the file isn't changed.
    Dialog {
        id: detailsDialog
        objectName: "detailsDialog"
        anchors.centerIn: parent
        width: page.width - 48
        modal: true
        title: qsTr("Edit Details")
        property int bookId: 0
        function openFor(id) {
            const d = page.app.bookDetails(id)
            bookId = id
            titleField.text = d.title || ""
            authorField.text = d.author || ""
            open()
        }
        ColumnLayout {
            width: page.width - 96   // the dialog's width less its padding (not bound to the dialog: a loop)
            spacing: 6
            Label { text: qsTr("Title"); color: page.theme.muted; font.pixelSize: page.theme.small }
            TextField { id: titleField; objectName: "detailsTitle"; Layout.fillWidth: true; color: page.theme.fg }
            Label { text: qsTr("Author"); color: page.theme.muted; font.pixelSize: page.theme.small }
            TextField { id: authorField; objectName: "detailsAuthor"; Layout.fillWidth: true; color: page.theme.fg }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Shown in the library, the reader and on your other devices. The book's file isn't changed.")
                color: page.theme.muted
                font.pixelSize: page.theme.small
            }
        }
        footer: DialogButtonBox {
            Button { text: qsTr("Cancel"); flat: true; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
            Button {
                objectName: "detailsSave"
                text: qsTr("Save")
                enabled: titleField.text.trim().length > 0
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
        }
        onAccepted: page.app.setBookDetails(bookId, titleField.text, authorField.text)
    }

    Dialog {
        id: removeDialog
        anchors.centerIn: parent
        width: page.width - 48   // set: the wrapped text and the dialog's width no longer wait on each other
        modal: true
        title: qsTr("Remove “%1”?").arg(page.menuBookTitle)
        standardButtons: Dialog.Cancel | Dialog.Ok
        Label { text: qsTr("The book and its place are removed from this phone. Its words stay in the Word List."); wrapMode: Text.Wrap; width: page.width - 96 }
        onAccepted: page.app.removeBook(page.menuBookId)
    }

    // The book's collections: check the ones it is in; a new one by name.
    Dialog {
        id: collectionsDialog
        objectName: "collectionsDialog"
        anchors.centerIn: parent
        width: page.width - 48
        modal: true
        title: qsTr("Collections")
        property var rows: []
        onAboutToShow: { rows = page.app.collectionsFor(page.menuBookId); newName.text = ""; newError.text = "" }
        ColumnLayout {
            width: parent.width
            spacing: 4
            Repeater {
                model: collectionsDialog.rows
                delegate: CheckBox {
                    required property var modelData
                    objectName: "collection-" + modelData.name
                    Layout.fillWidth: true
                    text: modelData.name
                    checked: modelData.has
                    onToggled: page.app.setInCollection(modelData.id, page.menuBookId, checked)
                }
            }
            Label {
                visible: collectionsDialog.rows.length === 0
                text: qsTr("No Collections Yet")
                color: page.theme.muted
            }
            RowLayout {
                Layout.fillWidth: true
                TextField {
                    id: newName
                    objectName: "newCollectionName"
                    Layout.fillWidth: true
                    placeholderText: qsTr("New Collection")
                    color: page.theme.fg
                    onAccepted: addCollection.clicked()
                }
                Button {
                    id: addCollection
                    objectName: "newCollectionAdd"
                    text: qsTr("Add")
                    onClicked: {
                        const problem = page.app.createCollection(newName.text, page.menuBookId)
                        newError.text = problem
                        if (problem.length === 0) { newName.text = ""; collectionsDialog.rows = page.app.collectionsFor(page.menuBookId) }
                    }
                }
            }
            Label { id: newError; Layout.fillWidth: true; visible: text.length > 0; wrapMode: Text.Wrap; color: page.theme.accent; font.pixelSize: page.theme.small }
        }
        standardButtons: Dialog.Close
    }

    // The filters: Library, Languages, Collections (press and hold a collection to add books, rename or delete it).
    Drawer {
        id: filters
        objectName: "filterDrawer"
        edge: Qt.LeftEdge
        interactive: opened
        topPadding: page.app ? page.app.safeTop : 0
        bottomPadding: 0
        leftPadding: page.app ? page.app.safeLeft : 0
        rightPadding: 0
        width: leftPadding + Math.min(320, page.width * 0.85)
        height: page.height
        background: Rectangle { color: page.theme.surface }
        // Dragged to the left, it closes: the bar on that edge says it can be dragged.
        GrabBar {
            objectName: "filterDrawerBar"
            vertical: true
            tone: page.theme.muted
            z: 5
            anchors.right: parent.right
            anchors.rightMargin: 5
            anchors.verticalCenter: parent.verticalCenter
        }
        ListView {
            id: filterList
            anchors.fill: parent
            clip: true
            model: page.app ? page.app.libraryFilters : []
            delegate: Column {
                id: entry
                required property var modelData
                required property int index
                width: ListView.view.width
                Label {
                    visible: entry.index === 0 || filterList.model[entry.index - 1].group !== entry.modelData.group
                    width: parent.width
                    leftPadding: 16
                    topPadding: 14
                    bottomPadding: 4
                    text: entry.modelData.group.toUpperCase()
                    font.pixelSize: page.theme.px(12)
                    font.weight: Font.DemiBold
                    font.letterSpacing: 1
                    color: page.theme.muted
                }
                ItemDelegate {
                    objectName: "filter-" + entry.modelData.key
                    width: parent.width
                    height: 46
                    leftPadding: 16
                    contentItem: RowLayout {
                        Label {
                            Layout.fillWidth: true
                            text: entry.modelData.name
                            elide: Text.ElideRight
                            color: page.app.libraryFilter === entry.modelData.key ? page.theme.accent : page.theme.fg
                            font.weight: page.app.libraryFilter === entry.modelData.key ? Font.DemiBold : Font.Normal
                        }
                        Label { text: entry.modelData.count; color: page.theme.muted; font.pixelSize: page.theme.small }
                    }
                    onClicked: { page.app.libraryFilter = entry.modelData.key; filters.close() }
                    onPressAndHold: if (entry.modelData.key.startsWith("collection:")) {
                        collectionEdit.collectionId = parseInt(entry.modelData.key.substring(11))
                        collectionEdit.oldName = entry.modelData.name
                        collectionEdit.open()
                    }
                }
            }
            footer: ItemDelegate {
                objectName: "filterNewCollection"
                width: ListView.view.width
                leftPadding: 16
                text: qsTr("+ New Collection")
                onClicked: { collectionEdit.collectionId = 0; collectionEdit.oldName = ""; collectionEdit.open() }
            }
        }
    }
    // New Collection; or one's menu: Add Books From Library, its name, Delete.
    Dialog {
        id: collectionEdit
        objectName: "collectionEdit"
        property int collectionId: 0
        property string oldName: ""
        anchors.centerIn: parent
        width: page.width - 48
        modal: true
        title: collectionId > 0 ? oldName : qsTr("New Collection")
        onAboutToShow: { editName.text = oldName; editError.text = "" }
        ColumnLayout {
            width: parent.width
            Button {
                objectName: "collectionPickBooks"
                Layout.fillWidth: true
                Layout.bottomMargin: 8
                visible: collectionEdit.collectionId > 0
                text: qsTr("Add Books From Library…")
                onClicked: {
                    collectionEdit.close()
                    filters.close()
                    page.pickBooksRequested(collectionEdit.collectionId, collectionEdit.oldName)
                }
            }
            TextField { id: editName; objectName: "collectionName"; Layout.fillWidth: true; placeholderText: qsTr("Collection Name"); color: page.theme.fg }
            Label { id: editError; Layout.fillWidth: true; visible: text.length > 0; wrapMode: Text.Wrap; color: page.theme.accent; font.pixelSize: page.theme.small }
        }
        footer: RowLayout {
            spacing: 8
            Button {
                objectName: "collectionDelete"
                visible: collectionEdit.collectionId > 0
                Layout.leftMargin: 12
                Layout.bottomMargin: 12
                flat: true
                text: qsTr("Delete Collection")
                onClicked: { page.app.deleteCollection(collectionEdit.collectionId); collectionEdit.close() }
            }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("Cancel"); flat: true; Layout.bottomMargin: 12; onClicked: collectionEdit.close() }
            Button {
                objectName: "collectionSave"
                text: collectionEdit.collectionId > 0 ? qsTr("Rename") : qsTr("Create")
                highlighted: true
                Layout.rightMargin: 12
                Layout.bottomMargin: 12
                onClicked: {
                    const problem = collectionEdit.collectionId > 0 ? page.app.renameCollection(collectionEdit.collectionId, editName.text)
                                                                    : page.app.createCollection(editName.text)
                    editError.text = problem
                    if (problem.length === 0) collectionEdit.close()
                }
            }
        }
    }

    SearchSheet { id: searchAll; objectName: "librarySearchSheet"; app: page.app; theme: page.theme }

    FileDialog {
        id: picker
        title: qsTr("Add Book")
        nameFilters: page.app ? page.app.bookFilters : [qsTr("All Files (*)")]
        onAccepted: page.app.importBook(selectedFile)
    }
    FileDialog {
        id: locatePicker
        title: qsTr("Locate Book File")
        nameFilters: page.app ? page.app.bookFilters : [qsTr("All Files (*)")]
        onAccepted: page.app.locateBook(page.menuBookId, selectedFile)
    }
    // An audiobook is a folder of sound files; a folder of audiobooks adds them all.
    FolderDialog {
        id: audioPicker
        title: qsTr("Add Audiobook")
        onAccepted: page.app.audio.addFolder(selectedFolder)
    }

    // Add Book: a "+" (option B of the mock-ups, 2026-12-16); its name with no books yet, where it is the way in.
    Button {
        id: addButton
        objectName: "addBookButton"
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 20
        text: page.audioSide ? qsTr("Add Audiobook") : qsTr("Add Book")
        Accessible.name: text
        enabled: page.audioSide ? !page.app.audio.looking : !page.app.busy
        readonly property bool named: page.audioSide ? page.app.audio.count === 0 : page.app.bookCount === 0
        font.pixelSize: page.theme.body
        font.weight: Font.DemiBold
        implicitHeight: 56
        implicitWidth: named ? implicitContentWidth + 48 : 56
        leftPadding: named ? 24 : 0
        rightPadding: named ? 24 : 0
        contentItem: Item {
            implicitWidth: addButton.named ? addLabel.implicitWidth : 26
            implicitHeight: 26
            Icon { anchors.centerIn: parent; visible: !addButton.named; width: 26; height: 26; name: "plus"; color: page.theme.accentText }
            Label { id: addLabel; anchors.centerIn: parent; visible: addButton.named; text: addButton.text; font: addButton.font; color: page.theme.accentText }
        }
        background: Rectangle { radius: addButton.named ? 28 : 18; color: page.theme.accent; opacity: addButton.enabled ? 1 : 0.5 }
        onClicked: {
            if (!page.audioSide) picker.open()
            else if (!page.app.audio.pickFolder()) audioPicker.open()
        }
    }

    // Messages ("Added …", why a book couldn't be added) for a few seconds.
    Rectangle {
        id: toast
        anchors.left: parent.left
        anchors.right: addButton.left
        anchors.bottom: parent.bottom
        anchors.margins: 20
        height: toastText.implicitHeight + 24
        radius: 8
        color: page.theme.pop
        border.color: page.theme.line
        visible: toastText.text.length > 0 && toastTimer.running
        Label {
            id: toastText
            anchors.fill: parent
            anchors.margins: 12
            text: page.app.message
            wrapMode: Text.Wrap
            font.pixelSize: page.theme.small
            color: page.theme.fg
        }
        Timer { id: toastTimer; interval: 6000 }
        Connections {
            target: page.app
            function onMessageChanged() { if (page.app.message.length > 0) toastTimer.restart() }
        }
    }
}
