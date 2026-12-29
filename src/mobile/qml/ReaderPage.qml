// Reading: swipe to turn the page (a tap never turns it: the owner kept turning pages by tapping a word, 2026-11-27);
// tap for the menu (Library, Contents and Notebook, Search, Bookmark, text and theme). Press and hold a word, and keep
// holding and drag to take in more words; lifting the finger shows what to do with them: highlight, note,
// Dictionary, Translate, Copy.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Page {
    id: reader
    property MobileApp app
    property Theme theme
    property bool chrome: false
    property bool selecting: false
    property real pressY: 0
    // When a tap last closed the selection's bar (it closes on a press outside it): that tap does nothing more, or it
    // would select the word under it again (Tap a Word to Select It) or open the menu.
    property double dismissedAt: 0
    property double pinchedAt: 0   // when a pinch last ended: its fingers lifting is no swipe
    // The translation or the dictionary up (or closing): the page under it doesn't turn.
    // Contents and Notebook too.
    function sheetUp() { return sheet.visible || card.visible || nav.visible || look.visible }
    // When they last closed: a second swipe, made because the first didn't seem to close them, turned the page (the
    // owner's report, 2026-12-28).
    property double navClosedAt: 0
    // Practice, the Word List or Translate open beside the book: its pages don't turn (the owner's report, 2026-12-16:
    // a page turned while changing cards; then "block the book while any practice tab is open"), while Settings' Lock
    // the Page While Practicing is on (the default). Words on the page can still be selected, and a link still followed.
    function practiceUp() { return practiceShown && app !== null && app.options.lockPageWhilePracticing !== false }
    signal settingsRequested()
    signal closeRequested()
    signal speakRequested()

    function showChrome(on) { chrome = on }
    // The screenshot mode opens these by name.
    function showPart(name) {
        if (name === "contents") { nav.tab = 0; nav.open() }
        else if (name === "notebook") { nav.tab = 1; nav.open() }
        else if (name === "search") search.open()
        else if (name === "look") look.open()
        else if (name === "look-b") { look.sliders = true; look.open() }
        else if (name === "menu-b") { menuB = true; chrome = true }
        else if (name === "selection") { selectionBar.show(book.height * 0.3) }
        else if (name === "dictionary") { if (reader.app.showDictionary(book)) card.open() }
    }
    function lookUpSelection() { reader.app.lookUp(book) }

    background: Rectangle { color: reader.theme.bg }
    // Closing this screen closes its own book only (Show in Book can open another one meanwhile).
    property int openedId: 0
    Component.onCompleted: openedId = app.bookId
    StackView.onRemoved: if (app.bookId === openedId) app.closeBook()

    // Android's Back inside the reader first (Main.goBack): the practice under the book (its session first), then the
    // menu; only then does the book close.
    function backInside() {
        if (practiceShown) {
            if (dockLoader.item && dockLoader.item.backInside()) return true
            practiceShown = false
            return true
        }
        if (chrome) { chrome = false; return true }
        return askLeaveBookmark()
    }
    // Leaving the book on a page nothing was done on and that has no bookmark: Leave a Bookmark on This Page? first
    // (the owner's request, 2026-12-13; as on the desktop). Asked once: its answer then leaves the book.
    property bool leaveAnswered: false
    function askLeaveBookmark() {
        if (leaveAnswered || !app.wouldAskToLeaveBookmark()) return false
        leaveBookmarkDialog.open()
        return true
    }
    function leave() {
        if (!askLeaveBookmark()) closeRequested()
    }

    // A tablet (or a phone on its side): Show English Alongside goes beside the page, else under it.
    readonly property bool wide: width >= 760
    // Practice, the Word List and Translate under the book (the owner's request, 2026-11-29: "split some of the screen
    // with the book, just like on desktop"); beside it on a wide screen.
    property bool practiceShown: false
    // Practice's height under the book, as last dragged (half the screen at first).
    readonly property real dockHeight: Math.round(height * Math.max(20, Math.min(85, app ? (app.options.practiceDockPct || 50) : 50)) / 100)
    // Pulled or flicked all the way up (the owner's request, 2026-12-16): over the whole page, the book's layout kept
    // under it (laid out for the height above, not for none); dragged down, the height it is let go at.
    readonly property bool dockFull: !wide && app ? app.options.practiceDockFull === true : false
    readonly property real fullDockHeight: alongsidePanel.visible ? alongsidePanel.y : footer.y
    readonly property int fullStrip: 40   // the dock's drag strip over the whole page

    // Practice on the other side (the owner's request, 2026-12-07, as on the desktop): on a wide screen on the book's
    // left, upright above it.
    readonly property bool dockFirst: app ? app.options.practiceOnLeft === true : false

    // Held sideways, a word's translation and its Dictionary card are a panel beside the page, at its right, instead of
    // a sheet from the bottom (the owner's choice, 2026-12-28). With Practice on the left they are at the left, over
    // it: the page keeps its place.
    readonly property bool sideways: width > height && width >= 560
    readonly property bool sheetsOnLeft: wide && practiceShown && dockFirst
    readonly property real sheetWidth: Math.round(Math.min(380, Math.max(280, width * 0.44)))
    // What the panel takes of the page's width, at the right (Practice and English Alongside there are under it).
    readonly property real panelRoom: sideways && !sheetsOnLeft && (sheet.visible || card.visible || look.visible) ? sheetWidth : 0
    onPanelRoomChanged: book.keepSelectionInView(panelRoom > 0)

    BookPage {
        id: book
        objectName: "bookPage"
        anchors.top: parent.top
        anchors.topMargin: !reader.wide && practiceDock.visible && reader.dockFirst ? reader.dockHeight : 0
        anchors.left: practiceDock.visible && reader.wide && reader.dockFirst ? practiceDock.right : parent.left
        anchors.right: practiceDock.visible && reader.wide && !reader.dockFirst ? practiceDock.left
                       : alongsidePanel.visible && reader.wide ? alongsidePanel.left : parent.right
        anchors.rightMargin: Math.max(0, reader.panelRoom - (!reader.wide ? 0
                                                             : practiceDock.visible && !reader.dockFirst ? practiceDock.width
                                                             : alongsidePanel.visible ? alongsidePanel.width : 0))
        // Under the book: Practice at the height it was last left at (not the one being dragged: the page is laid out
        // again only when the finger lifts), and English Alongside.
        anchors.bottom: footer.top
        anchors.bottomMargin: reader.wide ? 0
                              : (practiceDock.visible && !reader.dockFirst ? reader.dockHeight : 0) + (alongsidePanel.visible ? alongsidePanel.height : 0)
        app: reader.app
        steady: reader.selecting
        onPositionChanged: reader.app.pageMoved(book)
        onReadyChanged: reader.app.pageMoved(book)

        TapHandler {
            enabled: !reader.selecting
            onTapped: (point) => {
                if (Date.now() - reader.dismissedAt < 500) return   // this tap closed the selection's bar
                if (card.opened) { card.close(); return }   // it can be over the other one
                if (sheet.opened) { sheet.close(); return }
                if (look.opened) { look.close(); return }
                if (book.hasSelection) {
                    // The selection goes, and its bar with it (left open, it took the next tap).
                    book.clearSelection()
                    if (selectionBar.opened) selectionBar.close()
                    return
                }
                // A link (a footnote, another chapter, a web page) or a picture.
                if (book.tapAt(point.position.x, point.position.y)) return
                // Tap a Word to Select It (on by default; the owner's request, 2026-11-29): the word, felt, and what to
                // do with it. A long press and drag still takes several words.
                if (reader.app.options.tapSelectsWord === true && book.selectWordAt(point.position.x, point.position.y)) {
                    reader.chrome = false
                    reader.app.haptic("tick")
                    selectionBar.show(point.position.y)
                    return
                }
                // Anywhere else on the page: the menu. Pages turn only by swiping.
                reader.chrome = !reader.chrome
            }
            onLongPressed: {
                if (book.selectWordAt(point.position.x, point.position.y)) {
                    reader.selecting = true
                    reader.chrome = false
                    reader.pressY = point.position.y
                    reader.app.haptic("tick")   // felt: a word is selected (the finger covers it)
                }
            }
        }
        // Swipes turn pages; after a long press, dragging takes in more words.
        DragHandler {
            id: drag
            target: null
            xAxis.enabled: true
            yAxis.enabled: reader.selecting
            property real swipeX: 0   // how far the finger moved sideways, while it is down
            property real swipeY: 0   // and up or down
            // Begun with the translation or the dictionary up (a swipe that only closes it), or part of a pinch: no
            // page turn (the owner's request, 2026-12-06: the page changed with the translation up).
            property bool noTurn: false
            onCentroidChanged: {
                if (!active) return
                swipeX = centroid.position.x - centroid.pressPosition.x
                swipeY = centroid.position.y - centroid.pressPosition.y
                if (reader.selecting) book.extendSelectionTo(centroid.position.x, centroid.position.y)
            }
            onActiveChanged: {
                if (active) {
                    swipeX = 0
                    swipeY = 0
                    noTurn = reader.sheetUp() || reader.practiceUp() || Date.now() - reader.navClosedAt < 600
                    return
                }
                if (reader.selecting) return
                // Mostly sideways: a finger that went more up or down than across (scrolling something) turns nothing.
                const sideways = Math.abs(swipeY) * 1.2 <= Math.abs(swipeX)
                // A swipe on the locked page: why nothing turns.
                if (reader.practiceUp() && !reader.sheetUp() && sideways && Math.abs(swipeX) > 40) {
                    lockedLabel.visible = true
                    lockedTimer.restart()
                }
                if (noTurn || reader.practiceUp() || pagePinch.active || Date.now() - reader.pinchedAt < 400) return
                if (!sideways) return
                // Right to left, a swipe to the right goes forward.
                const forward = reader.app.rightToLeft ? swipeX > 40 : swipeX < -40
                const back = reader.app.rightToLeft ? swipeX < -40 : swipeX > 40
                if (forward) book.nextPage()
                else if (back) book.previousPage()
            }
        }
        // Pinch: the text size changes as the fingers move, a step (10%) at a time, the page laid out again at each
        // step as on the desktop (the owner's requests, 2026-12-06: pinch to zoom in and out; then "resize the text in
        // real time like it does on desktop"), between the sizes Text Size allows.
        PinchHandler {
            id: pagePinch
            objectName: "pagePinch"
            target: null
            enabled: !reader.selecting && !reader.sheetUp()
            property real startSize: 100
            readonly property int size: Math.max(60, Math.min(250, Math.round(startSize * activeScale / 10) * 10))
            onActiveChanged: {
                if (active) {
                    startSize = reader.app.textSize
                    reader.chrome = false
                    return
                }
                reader.pinchedAt = Date.now()
                pinchLabel.visible = false
            }
            onSizeChanged: if (active && size !== reader.app.textSize) {
                reader.app.textSize = size
                pinchLabel.text = qsTr("Text Size %1 %").arg(size)
                pinchLabel.visible = true
            }
        }
        // Lifting the finger after a long press shows what to do with the words.
        PointHandler {
            onActiveChanged: if (!active && reader.selecting) {
                reader.selecting = false
                if (book.hasSelection) selectionBar.show(reader.pressY)
            }
        }
    }

    // Practice beside the book: the Words screen (Practice, Word List, Translate), docked under the page (beside it on
    // a wide screen), above English Alongside when both are on.
    Rectangle {
        id: practiceDock
        objectName: "practiceDock"
        visible: reader.practiceShown
        color: reader.theme.bg
        // On the book's right (or left), or under it (or above it): Settings' practiceOnLeft. Placed by x and y, not by
        // anchors switched from one edge to the other: for a moment both edges held it, it stretched to the full height
        // and kept that height (its height binding didn't run again).
        x: reader.wide && !reader.dockFirst ? parent.width - width : 0
        y: reader.wide || reader.dockFirst ? 0 : (alongsidePanel.visible ? alongsidePanel.y : footer.y) - height
        width: reader.wide ? Math.min(420, parent.width * 0.45) : parent.width
        height: reader.wide ? parent.height - footer.height
              : dockResizer.dragHeight > 0 ? dockResizer.dragHeight
              : reader.dockFull ? reader.fullDockHeight : reader.dockHeight
        z: 2
        // Every touch on it stays on it: none reaches the page under it (or under the dock pulled over the whole page).
        MouseArea {
            objectName: "practiceDockBlocker"
            anchors.fill: parent
            z: -1
            acceptedButtons: Qt.AllButtons
            onWheel: (wheel) => wheel.accepted = true
        }
        // The line between it and the book, on the book's side.
        Rectangle {
            x: reader.wide && reader.dockFirst ? parent.width - 1 : 0
            y: !reader.wide && reader.dockFirst ? parent.height - 1 : 0
            width: reader.wide ? 1 : parent.width
            height: reader.wide ? parent.height : 1
            color: reader.theme.line
            z: 1
        }
        // Its edge facing the book: drag toward the book for more practice, away for more page (the owner's request,
        // 2026-12-06). The page is laid out again for the new height when the finger lifts. All the way (or a flick
        // that way): over the whole page; from there dragged back, the height it is let go at (the owner's request,
        // 2026-12-16). A double tap: the whole page, or back.
        MouseArea {
            id: dockResizer
            objectName: "practiceResizer"
            visible: !reader.wide
            z: 3
            anchors.left: parent.left
            anchors.right: parent.right
            // Inside the dock when it covers the page (nothing of the book left to reach into), in a strip of its own
            // above the sections (over them, it took the taps on their upper half), as tall as the sheets' strip
            // (SheetResizer.qml) so a thumb finds it (the owner's choice, 2026-12-21: "Taller strip only").
            y: reader.dockFirst ? parent.height - (reader.dockFull ? reader.fullStrip : 16) : (reader.dockFull ? 0 : -12)
            height: reader.dockFull ? reader.fullStrip : 28
            preventStealing: true
            property real startY: 0
            property real startHeight: 0
            property real dragHeight: -1
            // The finger's last moves (toward a taller dock: positive), for a flick's speed.
            property real lastGrow: 0
            property double lastAt: 0
            property real speed: 0   // pixels a millisecond, toward a taller dock
            property double pressAt: 0
            function grow(sceneY) { return reader.dockFirst ? sceneY - startY : startY - sceneY }
            onPressed: (mouse) => {
                startY = mapToItem(null, mouse.x, mouse.y).y
                startHeight = practiceDock.height
                lastGrow = 0
                lastAt = Date.now()
                pressAt = lastAt
                speed = 0
            }
            onPositionChanged: (mouse) => {
                const g = grow(mapToItem(null, mouse.x, mouse.y).y)
                const now = Date.now()
                if (now > lastAt) speed = speed * 0.3 + 0.7 * (g - lastGrow) / (now - lastAt)
                lastGrow = g
                lastAt = now
                // Under the book its top edge is dragged (up: taller); above the book its bottom edge (down: taller).
                dragHeight = Math.max(reader.height * 0.2, Math.min(reader.fullDockHeight, startHeight + g))
            }
            // The dock stays at the height the finger left it at: a flick (none when the touch was taken away) or the
            // whole page.
            function settle(flick) {
                const h = dragHeight
                dragHeight = -1
                if (h < 0) return   // a tap
                if (flick > 0.8 || h >= reader.fullDockHeight * 0.92) {
                    reader.app.setOption("practiceDockFull", true)
                    return
                }
                if (flick < -0.8 && reader.dockFull) {   // flicked back down from the whole page: its height before
                    reader.app.setOption("practiceDockFull", false)
                    return
                }
                reader.app.setOption("practiceDockPct", Math.round(h * 100 / reader.height))
                reader.app.setOption("practiceDockFull", false)
            }
            onReleased: {
                // A flick lasts only while the finger moves: one stopped a moment ago is no flick. A short, quick
                // drag counts too (its moves can come too close together to time).
                const now = Date.now()
                const quick = now - pressAt < 180 && Math.abs(lastGrow) >= 48 ? (lastGrow > 0 ? 1 : -1) : 0
                settle(quick !== 0 ? quick : (now - lastAt < 120 ? speed : 0))
            }
            // Android took the touch (its own gesture near the status bar): the dock stays where the finger had it.
            // Before, it went back to its height before the drag, the whole page after a flick up, so a drag down
            // from there snapped back up (the owner's report, 2026-12-21: "I start dragging it down and it snaps it
            // back up again"; the sheets had the same fault: SheetResizer.qml).
            onCanceled: settle(0)
            onDoubleClicked: reader.app.setOption("practiceDockFull", !reader.dockFull)
            // The grip, in the middle of the edge.
            Rectangle {
                anchors.centerIn: parent
                width: 40
                height: 4
                radius: 2
                color: reader.theme.muted
                opacity: dockResizer.pressed ? 0.9 : 0.5
            }
        }
        Loader {
            id: dockLoader
            anchors.fill: parent
            anchors.topMargin: reader.wide || reader.dockFirst ? 0 : reader.dockFull ? reader.fullStrip : 1
            anchors.bottomMargin: !reader.wide && reader.dockFirst ? (reader.dockFull ? reader.fullStrip : 1) : 0
            anchors.leftMargin: reader.wide && !reader.dockFirst ? 1 : 0
            anchors.rightMargin: reader.wide && reader.dockFirst ? 1 : 0
            active: reader.practiceShown
            sourceComponent: WordsPage {
                objectName: "dockedWords"
                app: reader.app
                theme: reader.theme
                docked: true
                onSpeakRequested: reader.speakRequested()
                onCloseRequested: reader.practiceShown = false
            }
        }
    }

    // Show English Alongside: each paragraph of the screen in the reader's language, in the same order.
    Rectangle {
        id: alongsidePanel
        objectName: "alongsidePanel"
        visible: reader.app.alongside
        color: reader.theme.surface
        anchors.right: parent.right
        anchors.bottom: footer.top
        width: reader.wide ? Math.min(380, parent.width * 0.4) : parent.width
        height: reader.wide ? parent.height - footer.height : Math.round(parent.height * 0.4)
        readonly property var data_: reader.app.alongsideText
        Rectangle { width: reader.wide ? 1 : parent.width; height: reader.wide ? parent.height : 1; color: reader.theme.line }
        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 4
            anchors.topMargin: 4
            spacing: 2
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: (alongsidePanel.data_.title || "").toUpperCase()
                    font.pixelSize: reader.theme.px(12)
                    font.weight: Font.DemiBold
                    font.letterSpacing: 1
                    color: reader.theme.muted
                }
                IconButton { objectName: "alongsideClose"; theme: reader.theme; iconName: "close"; iconColor: reader.theme.muted; text: qsTr("Close"); onClicked: reader.app.alongside = false }
            }
            Label {
                objectName: "alongsideStatus"
                Layout.fillWidth: true
                Layout.rightMargin: 12
                visible: text.length > 0
                text: alongsidePanel.data_.status || ""
                wrapMode: Text.Wrap
                font.pixelSize: reader.theme.small
                color: reader.theme.muted
            }
            ListView {
                id: alongsideList
                objectName: "alongsideList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 10
                model: alongsidePanel.data_.paragraphs || []
                delegate: Label {
                    required property var modelData
                    width: alongsideList.width - 12
                    visible: modelData.english.length > 0 || alongsidePanel.data_.waiting === true
                    height: visible ? implicitHeight : 0
                    text: modelData.english.length > 0 ? modelData.english : "…"
                    wrapMode: Text.Wrap
                    font.family: reader.theme.serif
                    font.pixelSize: reader.theme.body
                    color: modelData.english.length > 0 ? reader.theme.fg : reader.theme.muted
                }
                footer: Item { width: 1; height: 12 }
            }
        }
    }

    // Page and chapter, always shown at the bottom.
    Rectangle {
        id: footer
        anchors.bottom: parent.bottom
        width: parent.width
        height: 28
        color: reader.theme.bg
        // The rest of the band opens the menu: always a place for it, also on a full page where every tap on the text
        // selects a word (Tap a Word to Select It; found on the emulator, 2026-11-30).
        MouseArea {
            objectName: "footerMenu"
            anchors.fill: parent
            onClicked: reader.chrome = !reader.chrome
        }
        // "Page 7 of 1,180 · 6 min left in chapter": a tap on it switches to the pages left (and back).
        Label {
            id: footerText
            objectName: "footerText"
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: -reader.panelRoom / 2   // under the page, beside a word's panel
            text: reader.app.pageText + (reader.app.chapterLeft.length > 0 ? "   ·   " + reader.app.chapterLeft : "")
            readonly property real room: footer.width - reader.panelRoom - 16
            TextMetrics { id: footerWords; font.family: footerText.font.family; font.pixelSize: reader.theme.px(12); text: footerText.text }
            font.pixelSize: Math.max(9, Math.floor(reader.theme.px(12) * Math.min(1, room / Math.max(1, footerWords.advanceWidth))))
            color: reader.theme.muted
            MouseArea {
                anchors.fill: parent
                anchors.margins: -10
                onClicked: reader.app.toggleChapterLeft()
            }
        }
    }

    // The menu: tap the middle of the page.
    Rectangle {
        id: topBar
        visible: reader.chrome
        width: parent.width
        height: 56
        color: reader.theme.surface
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 2
            anchors.rightMargin: 2
            spacing: 0
            IconButton { theme: reader.theme; iconName: "back"; text: qsTr("Library"); onClicked: reader.leave() }
            Label {
                Layout.fillWidth: true
                text: reader.app.bookTitle
                elide: Text.ElideRight
                font.pixelSize: reader.theme.body
                font.weight: Font.DemiBold
                color: reader.theme.fg
            }
            // (Lock the Page While Practicing is in the practice panel's header on the phone: WordsPage, lockButton.)
            IconButton { objectName: "contentsButton"; theme: reader.theme; iconName: "toc"; text: qsTr("Contents and Notebook"); onClicked: { nav.tab = 0; nav.open() } }
            IconButton { objectName: "searchButton"; theme: reader.theme; iconName: "search"; text: qsTr("Search This Book"); onClicked: search.open() }
            IconButton {
                objectName: "practiceButton"
                theme: reader.theme
                iconName: "cards"
                text: reader.practiceShown ? qsTr("Close Practice") : qsTr("Practice Beside the Book")
                iconColor: reader.practiceShown ? reader.theme.accent : reader.theme.fg
                onClicked: { reader.practiceShown = !reader.practiceShown; reader.chrome = false }
            }
            IconButton {
                objectName: "bookmarkButton"
                theme: reader.theme
                iconName: "bookmark"
                text: reader.app.pageBookmarked ? qsTr("Remove the Bookmark") : qsTr("Bookmark This Page")
                filled: reader.app.pageBookmarked
                iconColor: reader.app.pageBookmarked ? reader.theme.accent : reader.theme.fg
                onClicked: reader.app.toggleBookmark()
            }
            BarButton {
                objectName: "lookButton"
                text: "Aa"
                theme: reader.theme
                textColor: reader.theme.fg
                font.pixelSize: reader.theme.px(18)
                font.family: reader.theme.serif
                onClicked: { reader.chrome = false; look.open() }
            }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: reader.theme.line }
    }
    // The chapter, how far into the book, and moving around. Every edge in line with the ones over and under it (the owner's
    // report, 2026-12-28: "nothing is lined up"), and no taller than it needs to be.
    property bool menuB: false   // PREVIEW ONLY: variant B
    function setPlace() {
        // The place in the book set by hand (the owner's request, 2026-12-17): otherwise it never goes back. Moving it
        // back is asked first.
        const q = reader.app.placeQuestion()
        if (q.back) {
            setPlaceText.text = q.text
            setPlaceDialog.open()
        } else if (reader.app.setPlaceHere()) {
            reader.chrome = false
        }
    }
    component MenuFrame: Rectangle {
        property bool pressed: false
        radius: 20
        color: pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.2) : "transparent"
        border.color: Qt.alpha(reader.theme.muted, 0.6)
    }
    component MenuButton: Button {
        id: menuButton
        Layout.fillWidth: true
        Layout.preferredWidth: 1   // side by side: the same width, whatever their words
        implicitHeight: 40
        flat: true
        font.pixelSize: reader.theme.small
        background: MenuFrame { pressed: menuButton.down }
    }
    component MenuIcon: IconButton {
        id: menuIcon
        theme: reader.theme
        implicitWidth: 56
        implicitHeight: 40
        background: MenuFrame { pressed: menuIcon.down }
    }
    component MenuCell: AbstractButton {
        id: cell
        property string iconName
        property bool on: false
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        implicitHeight: 52
        contentItem: ColumnLayout {
            spacing: 2
            Icon { Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: 24; Layout.preferredHeight: 24; name: cell.iconName; color: cell.on ? reader.theme.accent : reader.theme.fg }
            Label { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; text: cell.text; elide: Text.ElideRight; font.pixelSize: reader.theme.px(11); color: cell.on ? reader.theme.accent : reader.theme.fg }
        }
        background: Rectangle { radius: 10; color: cell.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.18) : "transparent" }
    }
    Rectangle {
        id: bottomBar
        objectName: "bottomBar"
        visible: reader.chrome
        anchors.bottom: footer.top
        width: parent.width
        height: navColumn.implicitHeight + 20
        color: reader.theme.surface
        Rectangle { width: parent.width; height: 1; color: reader.theme.line }
        ColumnLayout {
            id: navColumn
            x: 12
            y: 10
            width: parent.width - 24
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: reader.app.chapterTitle
                elide: Text.ElideRight
                font.pixelSize: reader.theme.small
                color: reader.theme.fg
            }
            Rectangle {
                Layout.fillWidth: true
                height: 4
                radius: 2
                color: reader.theme.line
                Rectangle { width: parent.width * reader.app.progress; height: parent.height; radius: 2; color: reader.theme.accent }
            }
            RowLayout {
                visible: !reader.menuB
                Layout.fillWidth: true
                Layout.topMargin: 2
                spacing: 8
                MenuIcon { objectName: "previousChapterButton"; iconName: "chapterPrevious"; text: qsTr("Previous Chapter"); onClicked: reader.app.previousChapter() }
                MenuButton { objectName: "goToPageButton"; text: qsTr("Go to Page or Percent"); onClicked: goTo.open() }
                MenuIcon { objectName: "nextChapterButton"; iconName: "chapterNext"; text: qsTr("Next Chapter"); onClicked: reader.app.nextChapter() }
            }
            RowLayout {
                visible: !reader.menuB
                Layout.fillWidth: true
                spacing: 8
                MenuButton { objectName: "setPlaceButton"; text: qsTr("Set My Place Here"); onClicked: reader.setPlace() }
                MenuButton {
                    objectName: "alongsideButton"
                    readonly property string language: reader.app.alongsideText.title || ""
                    text: reader.app.alongside ? qsTr("Hide %1 Alongside").arg(language) : qsTr("Show %1 Alongside").arg(language)
                    onClicked: reader.app.alongside = !reader.app.alongside
                }
            }
            RowLayout {
                visible: reader.menuB
                Layout.fillWidth: true
                spacing: 0
                MenuCell { iconName: "beginning"; text: qsTr("Beginning"); onClicked: reader.app.goToBeginning() }
                MenuCell { iconName: "chapterPrevious"; text: qsTr("Previous"); onClicked: reader.app.previousChapter() }
                MenuCell { iconName: "search"; text: qsTr("Go To"); onClicked: goTo.open() }
                MenuCell { iconName: "bookmark"; text: qsTr("My Place"); onClicked: reader.setPlace() }
                MenuCell { iconName: "translate"; on: reader.app.alongside; text: reader.app.alongsideText.title || ""; onClicked: reader.app.alongside = !reader.app.alongside }
                MenuCell { iconName: "chapterNext"; text: qsTr("Next"); onClicked: reader.app.nextChapter() }
            }
        }
    }

    Dialog {
        id: setPlaceDialog
        objectName: "setPlaceDialog"
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 380)
        modal: true
        title: qsTr("Set My Place Here?")
        Label {
            id: setPlaceText
            objectName: "setPlaceText"
            width: parent.width
            wrapMode: Text.Wrap
            font.pixelSize: reader.theme.body
            color: reader.theme.fg
        }
        footer: RowLayout {
            spacing: 8
            Item { Layout.fillWidth: true }
            Button { objectName: "setPlaceNo"; text: qsTr("Cancel"); flat: true; Layout.bottomMargin: 12; onClicked: setPlaceDialog.close() }
            Button {
                objectName: "setPlaceYes"
                text: qsTr("Set My Place")
                highlighted: true
                Layout.rightMargin: 12
                Layout.bottomMargin: 12
                onClicked: {
                    setPlaceDialog.close()
                    if (reader.app.setPlaceHere()) reader.chrome = false
                }
            }
        }
    }

    // After a jump: back to where the reader was (as on the desktop).
    Rectangle {
        id: backChip
        objectName: "backChip"
        z: 5
        visible: reader.app.backText.length > 0
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: reader.chrome ? bottomBar.top : book.bottom
        anchors.bottomMargin: 6
        width: backRow.implicitWidth + 28
        height: 36
        radius: 18
        color: reader.theme.pop
        border.color: reader.theme.line
        RowLayout {
            id: backRow
            anchors.centerIn: parent
            spacing: 6
            Icon { width: 18; height: 18; name: "undo"; color: reader.theme.accent }
            Label { text: reader.app.backText; font.pixelSize: reader.theme.small; color: reader.theme.fg }
        }
        MouseArea { anchors.fill: parent; onClicked: reader.app.goBack() }
    }

    // Sync brought a later place in this book from another device: offered here, at the top (as on the desktop).
    Rectangle {
        id: syncChip
        objectName: "syncChip"
        z: 5
        visible: (reader.app.syncedPlace.text || "").length > 0
        // It fades away on its own after a while (the owner's request, 2026-11-30); each place is offered once.
        opacity: 1
        onVisibleChanged: if (visible) { fadeChip.stop(); opacity = 1; chipTimer.restart() }
        Timer { id: chipTimer; interval: 12000; onTriggered: fadeChip.start() }
        SequentialAnimation {
            id: fadeChip
            NumberAnimation { target: syncChip; property: "opacity"; to: 0; duration: 800 }
            ScriptAction { script: reader.app.dismissSyncedPlace() }
        }
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: book.top
        anchors.topMargin: 8
        width: syncRow.implicitWidth + 20
        height: 38
        radius: 19
        color: reader.theme.pop
        border.color: reader.theme.accent
        RowLayout {
            id: syncRow
            anchors.centerIn: parent
            spacing: 4
            Label {
                Layout.leftMargin: 6
                text: reader.app.syncedPlace.text || ""
                font.pixelSize: reader.theme.small
                color: reader.theme.fg
                MouseArea { anchors.fill: parent; onClicked: reader.app.goToSyncedPlace() }
            }
            IconButton {
                objectName: "syncChipClose"
                theme: reader.theme
                iconName: "close"
                iconColor: reader.theme.muted
                text: qsTr("Dismiss")
                implicitWidth: 32
                implicitHeight: 32
                onClicked: reader.app.dismissSyncedPlace()
            }
        }
    }

    // Go to Page or Percent.
    Dialog {
        id: goTo
        objectName: "goToDialog"
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 380)
        modal: true
        title: qsTr("Go to Page or Percent")
        onOpened: { goToField.text = ""; goToError.text = ""; goToField.placeholderText = reader.app.pageOrPercentHint(); goToField.forceActiveFocus() }
        function go() {
            const problem = reader.app.goToPageOrPercent(goToField.text)
            if (problem.length > 0) goToError.text = problem
            else { goTo.close(); reader.chrome = false }
        }
        ColumnLayout {
            width: parent.width
            spacing: 8
            TextField {
                id: goToField
                objectName: "goToField"
                Layout.fillWidth: true
                inputMethodHints: Qt.ImhPreferNumbers | Qt.ImhNoPredictiveText
                color: reader.theme.fg
                onAccepted: goTo.go()
            }
            Label {
                id: goToError
                objectName: "goToError"
                Layout.fillWidth: true
                visible: text.length > 0
                wrapMode: Text.Wrap
                font.pixelSize: reader.theme.small
                color: reader.theme.accent
            }
        }
        footer: RowLayout {
            spacing: 8
            Button {
                objectName: "beginningButton"
                text: qsTr("Beginning")
                flat: true
                Layout.leftMargin: 12
                Layout.bottomMargin: 12
                onClicked: { goTo.close(); reader.chrome = false; reader.app.goToBeginning() }
            }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("Cancel"); flat: true; Layout.bottomMargin: 12; onClicked: goTo.close() }
            Button { objectName: "goToGo"; text: qsTr("Go"); highlighted: true; Layout.rightMargin: 12; Layout.bottomMargin: 12; onClicked: goTo.go() }
        }
    }

    Dialog {
        id: leaveBookmarkDialog
        objectName: "leaveBookmarkDialog"
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 380)
        modal: true
        title: qsTr("Leave a Bookmark")
        onOpened: { leaveNever.checked = false; leaveQuestion.text = reader.app.leaveBookmarkText() }
        function answer(bookmark) {
            if (leaveNever.checked) reader.app.setOption("askBookmarkOnClose", false)
            if (bookmark) reader.app.leaveBookmark()
            close()
        }
        // Answered, or put away (Back, a tap beside it: no bookmark): the book is left either way.
        onClosed: {
            if (reader.leaveAnswered) return
            reader.leaveAnswered = true
            reader.closeRequested()
        }
        ColumnLayout {
            width: parent.width
            spacing: 8
            Label { id: leaveQuestion; objectName: "leaveBookmarkQuestion"; Layout.fillWidth: true; wrapMode: Text.Wrap; color: reader.theme.fg }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: reader.theme.small
                color: reader.theme.muted
                text: qsTr("Nothing was selected, looked up or marked on it. A bookmark makes it the place to come back to, here and on your other devices.")
            }
            CheckBox {
                id: leaveNever
                objectName: "leaveBookmarkNever"
                text: qsTr("Don't Ask Again")
                contentItem: Label { leftPadding: leaveNever.indicator.width + leaveNever.spacing; text: leaveNever.text; color: reader.theme.fg; verticalAlignment: Text.AlignVCenter }
            }
        }
        footer: RowLayout {
            spacing: 8
            Item { Layout.fillWidth: true }
            Button { objectName: "leaveBookmarkNo"; text: qsTr("No Bookmark"); flat: true; onClicked: leaveBookmarkDialog.answer(false) }
            Button {
                objectName: "leaveBookmarkYes"
                text: qsTr("Leave Bookmark")
                highlighted: true
                Layout.rightMargin: 12
                Layout.bottomMargin: 12
                onClicked: leaveBookmarkDialog.answer(true)
            }
        }
    }

    // A footnote's text, over the page; Go to the Note jumps to it (Back returns).
    Dialog {
        id: footnote
        objectName: "footnoteDialog"
        anchors.centerIn: parent
        width: parent.width - 32
        modal: true
        title: qsTr("Footnote")
        property alias text: footnoteText.text
        ScrollView {
            width: parent.width
            implicitHeight: Math.min(footnoteText.implicitHeight, reader.height * 0.5)
            clip: true
            Label {
                id: footnoteText
                objectName: "footnoteText"
                width: footnote.availableWidth
                wrapMode: Text.Wrap
                font.family: reader.theme.serif
                font.pixelSize: reader.theme.body
                color: reader.theme.fg
            }
        }
        footer: RowLayout {
            spacing: 8
            Item { Layout.fillWidth: true }
            Button { objectName: "footnoteGo"; text: qsTr("Go to the Note"); flat: true; onClicked: { footnote.close(); reader.app.goToFootnote() } }
            Button { text: qsTr("Close"); highlighted: true; Layout.rightMargin: 12; Layout.bottomMargin: 12; onClicked: footnote.close() }
        }
    }

    // A picture from the book, full screen: pinch to zoom, drag to look around, double-tap for its whole size again.
    Popup {
        id: picture
        objectName: "pictureViewer"
        parent: Overlay.overlay
        x: 0
        y: 0
        width: parent ? parent.width : 400
        height: parent ? parent.height : 800
        padding: 0
        modal: true
        onClosed: reader.app.closeImage()
        Connections {
            target: reader.app
            function onImageChanged() {
                if (reader.app.shownImage.length > 0) { shown.scale = 1; shown.x = 0; shown.y = 0; picture.open() }
                else picture.close()
            }
        }
        background: Rectangle { color: "#000000" }
        Item {
            anchors.fill: parent
            clip: true
            Image {
                id: shown
                width: parent.width
                height: parent.height
                source: reader.app.shownImage
                fillMode: Image.PreserveAspectFit
                smooth: true
                mipmap: true
                PinchHandler { id: pinch; target: shown; scaleAxis.minimum: 1; scaleAxis.maximum: 6; rotationAxis.enabled: false }
                DragHandler { target: shown; enabled: shown.scale > 1.01 }
                TapHandler {
                    onDoubleTapped: { shown.scale = 1; shown.x = 0; shown.y = 0 }
                }
            }
            IconButton {
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: reader.app.safeTop + 4
                anchors.rightMargin: reader.app.safeRight + 4
                theme: reader.theme
                iconName: "close"
                iconColor: "#ffffff"
                text: qsTr("Close")
                onClicked: picture.close()
            }
        }
    }

    // Text and Layout: the font, size, spacing, margins, page width, pages side by side, page turns and the theme.
    LookPanel {
        id: look
        objectName: "lookPanel"
        app: reader.app
        theme: reader.theme
        page: book
        side: reader.sideways
        onLeft: reader.sheetsOnLeft
        sideWidth: reader.sheetWidth
        onSettingsRequested: reader.settingsRequested()
    }

    SelectionBar {
        id: selectionBar
        objectName: "selectionBar"
        app: reader.app
        theme: reader.theme
        page: book
        onClosed: reader.dismissedAt = Date.now()
        onNoteRequested: note.edit()
        onDictionaryRequested: {
            // No dictionary knows the word: the translation sheet, as on the desktop.
            if (reader.app.showDictionary(book)) card.open()
            else reader.lookUpSelection()
        }
        onTranslateRequested: reader.lookUpSelection()
        onExplainRequested: reader.app.explain(book)   // Explain This Sentence, in the same sheet
    }

    NoteEditor { id: note; app: reader.app; theme: reader.theme; page: book; onClosed: book.clearSelection() }
    Navigator {
        id: nav
        objectName: "navigator"
        app: reader.app
        theme: reader.theme
        onClosed: reader.navClosedAt = Date.now()
        onExportRequested: { nav.close(); notebookTools.exportNotebook() }
        onImportRequested: { nav.close(); notebookTools.importHighlights() }
    }
    NotebookTools { id: notebookTools; app: reader.app; theme: reader.theme }
    SearchSheet { id: search; app: reader.app; theme: reader.theme }

    Connections {
        target: reader.app
        function onLookupChanged() { if ((reader.app.lookup.text || "").length > 0 && !sheet.opened) sheet.open() }
        function onBookmarkQuestion(question, count) { bookmarkDialog.ask(question, count) }
        function onFootnoteShown(text) { footnote.text = text; footnote.open() }
    }

    // The app's messages while reading (a missing voice for Listen, no bookmarks yet), as the library shows them.
    Rectangle {
        id: toast
        objectName: "readerMessage"
        z: 10
        anchors.left: parent.left
        anchors.right: parent.right
        // Above the Back button and the menu's bottom row, not over them.
        anchors.bottom: backChip.visible ? backChip.top : reader.chrome ? bottomBar.top : footer.top
        anchors.margins: 16
        anchors.bottomMargin: backChip.visible || reader.chrome ? 8 : 16
        height: Math.max(toastText.implicitHeight + 24, toastUndo.visible ? toastUndo.height + 8 : 0)
        radius: 8
        color: reader.theme.pop
        border.color: reader.theme.line
        visible: toastText.text.length > 0 && toastTimer.running
        Label {
            id: toastText
            anchors.left: parent.left
            anchors.right: toastUndo.visible ? toastUndo.left : parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.margins: 12
            text: reader.app.message
            wrapMode: Text.Wrap
            font.pixelSize: reader.theme.small
            color: reader.theme.fg
        }
        Button {
            id: toastUndo
            objectName: "messageUndo"
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            height: 48
            visible: reader.app.messageUndo
            text: qsTr("Undo")
            onClicked: reader.app.undoHighlightRemoval()
        }
        Timer { id: toastTimer; interval: 6000 }
        Connections {
            target: reader.app
            function onMessageChanged() { if (reader.app.message.length > 0) toastTimer.restart() }
        }
    }

    // The text size while pinching.
    Label {
        id: pinchLabel
        objectName: "pinchLabel"
        visible: false
        z: 11
        anchors.horizontalCenter: parent.horizontalCenter
        y: 72
        padding: 10
        font.pixelSize: reader.theme.body
        color: reader.theme.fg
        background: Rectangle { color: reader.theme.pop; radius: 8; border.color: reader.theme.line }
    }
    // A swipe on the page while it is locked (Lock the Page While Practicing).
    Label {
        id: lockedLabel
        objectName: "pageLockedLabel"
        visible: false
        z: 11
        anchors.horizontalCenter: parent.horizontalCenter
        y: 72
        padding: 10
        text: qsTr("Page Locked While Practicing")
        font.pixelSize: reader.theme.body
        color: reader.theme.fg
        background: Rectangle { color: reader.theme.pop; radius: 8; border.color: reader.theme.line }
    }
    Timer { id: lockedTimer; interval: 1800; onTriggered: lockedLabel.visible = false }

    // A new bookmark where the book has others: remove the earlier one(s)? (as on the desktop)
    Dialog {
        id: bookmarkDialog
        objectName: "bookmarkDialog"
        property int count: 0
        property alias question: questionLabel.text
        function ask(q, n) { question = q; count = n; open() }
        anchors.centerIn: parent
        width: parent.width - 48
        modal: true
        title: qsTr("Bookmark Added")
        Label { id: questionLabel; width: parent.width; wrapMode: Text.Wrap; color: reader.theme.fg }
        footer: ColumnLayout {
            spacing: 4
            Button {
                objectName: "bookmarkRemovePrevious"
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                text: qsTr("Remove Previous Bookmark")
                highlighted: true
                onClicked: { reader.app.removeEarlierBookmarks(false); bookmarkDialog.close() }
            }
            Button {
                objectName: "bookmarkRemoveAll"
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                visible: bookmarkDialog.count > 1
                text: qsTr("Remove All %1").arg(bookmarkDialog.count)
                onClicked: { reader.app.removeEarlierBookmarks(true); bookmarkDialog.close() }
            }
            Button {
                objectName: "bookmarkKeep"
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                Layout.bottomMargin: 12
                text: bookmarkDialog.count === 1 ? qsTr("Keep Both") : qsTr("Keep All")
                onClicked: bookmarkDialog.close()
            }
        }
    }

    LookupSheet {
        id: sheet
        objectName: "lookupSheet"
        app: reader.app
        theme: reader.theme
        page: book
        side: reader.sideways
        onLeft: reader.sheetsOnLeft
        sideWidth: reader.sheetWidth
        onEntryWordRequested: card.open()   // over this sheet: closed, this one shows again
        onSettingsRequested: reader.settingsRequested()
        onClosed: if (!card.visible) book.clearSelection()
    }
    DictionarySheet {
        id: card
        objectName: "dictionarySheet"
        app: reader.app
        theme: reader.theme
        page: book
        side: reader.sideways
        onLeft: reader.sheetsOnLeft
        sideWidth: reader.sheetWidth
        onTranslateRequested: reader.lookUpSelection()
        onSettingsRequested: reader.settingsRequested()
        // (`visible`, not `opened`: a sheet still sliding in, for an engine chosen here, needs its words too.)
        onClosed: if (!sheet.visible) book.clearSelection()
    }
}
