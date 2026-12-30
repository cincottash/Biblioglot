// The window: the library first; a book opens the reader on top; Settings from either. Android's Back button
// goes back a screen (and closes the book when leaving the reader).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

ApplicationWindow {
    id: win
    required property MobileApp app
    width: 412
    height: 915
    visible: true
    // An iPad's window reaches under the status bar only when asked to; Android's does by itself.
    flags: Qt.platform.os === "ios" ? Qt.Window | Qt.ExpandedClientAreaHint : Qt.Window
    title: "Biblioglot"
    color: appTheme.bg
    // The phone's status bar and navigation bar, for the app's controls (style/ComboBox.qml, Menu.qml, Dialog.qml):
    // no list, menu or dialog opens under them, where its first entry couldn't be tapped (the owner's report,
    // 2026-12-20: the voice list's "The Phone's Choice" lay under the status bar; "the top status bar ... should just
    // never really be covered by any option that's clickable").
    readonly property int safeTop: app.safeTop
    readonly property int safeBottom: app.safeBottom
    // Since Qt 6.9 a window keeps clear of the bars by itself: the screens here do that already, and together it was a
    // gap of twice the bar's height.
    topPadding: 0
    bottomPadding: 0
    leftPadding: 0
    rightPadding: 0

    Theme { id: appTheme; colors: win.app.colors; fontScale: win.app.fontScale }

    // Text without a size of its own (buttons, fields, lists, menus): as large as the phone wants it.
    font.pixelSize: appTheme.px(Qt.application.font.pixelSize)

    // The controls (buttons, fields, sliders) in the theme's colors: a highlighted button in the accent color.
    palette.window: appTheme.bg
    palette.windowText: appTheme.fg
    palette.base: appTheme.pop
    palette.alternateBase: appTheme.surface
    palette.text: appTheme.fg
    palette.button: appTheme.surface
    palette.buttonText: appTheme.fg
    palette.dark: appTheme.accent
    palette.brightText: appTheme.accentText
    palette.mid: appTheme.line
    palette.midlight: appTheme.track
    palette.light: appTheme.pop
    palette.highlight: appTheme.accent
    palette.highlightedText: appTheme.accentText
    palette.placeholderText: appTheme.muted
    palette.toolTipBase: appTheme.pop
    palette.toolTipText: appTheme.fg

    // The screenshot mode opens a screen by name.
    function showScreen(name) {
        if (name === "settings") stack.push(settingsScreen)
        else if (name === "stats") stack.push(statsScreen)
        else if (name === "welcome") welcome.open()
        else if (name === "guide") stack.push(guideScreen)
        else if (name === "deleted") stack.push(deletedScreen)
        else if (name === "audiobooks") stack.currentItem.showSide(true)
        else if (name === "audiobook") win.showAudio()
        else if (name === "speak" || name === "conversation") { stack.push(speakScreen); if (name === "conversation") win.app.setSpeakMode("talk") }
        else if (name === "words" || name === "practice") { stack.push(wordsScreen); if (name === "practice") stack.currentItem.startPractice() }
        else if (name === "menu" && stack.currentItem && stack.currentItem.showChrome) stack.currentItem.showChrome(true)
        else if (name.startsWith("part:") && stack.currentItem && stack.currentItem.showPart) stack.currentItem.showPart(name.substring(5))
    }

    StackView {
        id: stack
        anchors.fill: parent
        // Nothing of a screen is drawn under the status bar or the navigation bar, a block that scrolls away
        // included (the owner's report, 2026-12-21: the Word List's search and the library's Continue Reading card
        // showed over the status bar). Pop-ups, menus and sheets are drawn above it and keep their own margins.
        clip: true
        anchors.topMargin: win.app.safeTop
        anchors.bottomMargin: win.app.safeBottom + (audioBar.visible ? audioBar.height : 0)
        anchors.leftMargin: win.app.safeLeft
        anchors.rightMargin: win.app.safeRight
        // A screen slides in in 0.17 s (Qt's own 0.4 s felt slow: taps don't count until it is there).
        component Slide: Transition {
            id: slide
            property real from
            property real to
            XAnimator { from: slide.from; to: slide.to; duration: 170; easing.type: Easing.OutCubic }
        }
        pushEnter: Slide { from: stack.width; to: 0 }
        pushExit: Slide { from: 0; to: -stack.width }
        popEnter: Slide { from: -stack.width; to: 0 }
        popExit: Slide { from: 0; to: stack.width }
        initialItem: LibraryPage {
            app: win.app
            theme: appTheme
            onSettingsRequested: stack.push(settingsScreen)
            onWordsRequested: (tab) => stack.push(wordsScreen, { tab: tab })
            onSpeakRequested: stack.push(speakScreen)
            onStatisticsRequested: stack.push(statsScreen)
            onGuideRequested: stack.push(guideScreen)
            onAudioRequested: win.showAudio()
            onPickBooksRequested: (id, name) => stack.push(pickBooksScreen, { collectionId: id, collectionName: name })
            onDetailsRequested: (id) => stack.push(detailsScreen, { bookId: id })
        }
    }
    // The audiobook that plays, or was paused, under every page but its own; not over the keyboard's.
    Rectangle {   // its color goes on under the phone's own bar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: audioBar.height + win.app.safeBottom
        visible: audioBar.visible
        color: appTheme.surface
    }
    AudioBar {
        id: audioBar
        objectName: "audioBar"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: win.app.safeLeft
        anchors.rightMargin: win.app.safeRight
        anchors.bottomMargin: win.app.safeBottom
        visible: win.app.audio.chosen && !win.onAudioPage && !Qt.inputMethod.visible
        app: win.app
        theme: appTheme
        onPageRequested: win.showAudio()
    }
    readonly property bool onAudioPage: stack.currentItem !== null && stack.currentItem.objectName === "audioPage"
    function showAudio() { if (win.app.audio.chosen && !win.onAudioPage) stack.push(audioScreen) }
    Component {
        id: audioScreen
        AudioPage { app: win.app; theme: appTheme; onCloseRequested: if (win.onAudioPage) stack.pop() }
    }
    Component {
        id: statsScreen
        StatsPage { app: win.app; theme: appTheme; onCloseRequested: stack.pop() }
    }
    Component {
        id: guideScreen
        GuidePage { app: win.app; theme: appTheme; onCloseRequested: stack.pop() }
    }

    Component {
        id: readerScreen
        ReaderPage {
            app: win.app
            theme: appTheme
            onSettingsRequested: stack.push(settingsScreen)
            onSpeakRequested: stack.push(speakScreen)
            onCloseRequested: stack.pop()
        }
    }
    Component {
        id: wordsScreen
        WordsPage {
            app: win.app
            theme: appTheme
            onSpeakRequested: stack.push(speakScreen)
            onCloseRequested: stack.pop()
        }
    }
    Component {
        id: speakScreen
        SpeakPage {
            app: win.app
            theme: appTheme
            onSettingsRequested: stack.push(settingsScreen)
            onCloseRequested: stack.pop()
        }
    }
    Component {
        id: settingsScreen
        SettingsPage {
            app: win.app
            theme: appTheme
            onCloseRequested: stack.pop()
            onRecentlyDeletedRequested: stack.push(deletedScreen)
        }
    }
    Component {
        id: pickBooksScreen
        PickBooksPage { app: win.app; theme: appTheme; onCloseRequested: stack.pop() }
    }
    Component {
        id: detailsScreen
        BookDetailsPage { app: win.app; theme: appTheme; onCloseRequested: stack.pop() }
    }
    Component {
        id: deletedScreen
        RecentlyDeletedPage { app: win.app; theme: appTheme; onCloseRequested: stack.pop() }
    }

    // At Gemini's daily limit, before a lookup that would ask it (the owner's request, 2026-12-20: "give me a warning and
    // ask me if I want to continue"; chosen: before each lookup; as on the desktop). Ask Anyway sends the question all
    // the same; the other button (and Back) goes on with the engine that answers instead, or gives the lookup up.
    Dialog {
        id: limitDialog
        objectName: "limitDialog"
        anchors.centerIn: parent
        width: Math.min(parent.width - 32, 420)
        modal: true
        closePolicy: Popup.CloseOnEscape   // answered by a button, not by a tap beside it
        title: qsTr("Daily Limit Reached")
        // The question's texts, kept while the dialog closes (the app's question is empty by then).
        property string text: ""
        property string anyway: ""
        property string other: ""
        property bool answered: false
        contentItem: ColumnLayout {
            spacing: 10
            Label {
                objectName: "limitText"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: appTheme.fg
                text: limitDialog.text
            }
            Button {
                objectName: "limitUseOther"
                Layout.fillWidth: true
                highlighted: true
                text: limitDialog.other
                onClicked: { limitDialog.answered = true; win.app.answerLimitQuestion(false) }
            }
            Button {
                objectName: "limitAskAnyway"
                Layout.fillWidth: true
                text: limitDialog.anyway
                onClicked: { limitDialog.answered = true; win.app.answerLimitQuestion(true) }
            }
        }
        onClosed: if (!answered) win.app.answerLimitQuestion(false)
    }
    Connections {
        target: win.app
        function onLimitQuestionChanged() {
            const q = win.app.limitQuestion
            if ((q.id || 0) > 0) {
                limitDialog.text = q.text
                limitDialog.anyway = q.anyway
                limitDialog.other = q.other
                limitDialog.answered = false
                limitDialog.open()
            } else {
                limitDialog.close()
            }
        }
    }

    // A sync held back a big deletion from another device (Sync.h): asked, once for each new one. Decide Later leaves it
    // in Settings › Safety.
    property string heldAnswered: ""
    Dialog {
        id: heldDialog
        objectName: "heldDialog"
        anchors.centerIn: parent
        width: Math.min(parent.width - 32, 420)
        modal: true
        title: qsTr("Delete Them Here Too?")
        Label {
            width: Math.min(win.width - 32, 420) - 48   // the dialog's width less its padding (not bound to the dialog: a loop)
            wrapMode: Text.Wrap
            color: appTheme.fg
            text: (win.app.sync.held || "") + "\n\n" + qsTr("Delete them on this phone too, or keep them? Kept, they come back on that device. Deleted, they stay in Recently Deleted.")
        }
        footer: DialogButtonBox {
            Button { objectName: "heldDelete"; text: qsTr("Delete Them Here Too"); onClicked: { win.app.deleteHeld(); heldDialog.close() } }
            Button { objectName: "heldKeep"; text: qsTr("Keep Them"); highlighted: true; onClicked: { win.app.keepHeld(); heldDialog.close() } }
            Button { objectName: "heldLater"; text: qsTr("Decide Later"); flat: true; onClicked: heldDialog.close() }
        }
        onClosed: win.heldAnswered = win.app.sync.held || ""
    }
    Connections {
        target: win.app
        function onSyncChanged() {
            const held = win.app.sync.held || ""
            if (held.length > 0 && held !== win.heldAnswered && !heldDialog.opened) heldDialog.open()
        }
    }

    // The first start: your language and the dictionaries.
    WelcomePage { id: welcome; objectName: "welcome"; app: win.app; theme: appTheme }
    Component.onCompleted: if (win.app.showWelcome) welcome.open()

    Connections {
        target: win.app
        // A book opened: its reader on top of the library (a reader or the Words screen open before, from Show in
        // Book, goes; Back then leads to the library).
        function onBookOpened() {
            if (stack.depth > 1) stack.pop(null, StackView.Immediate)
            stack.push(readerScreen)
        }
    }

    // Back (the owner's rule, 2026-11-29): a screen back at a time; on the library, only a second press within 2 s closes
    // the app ("Press Back again to close" after the first). Android 13 and later: MobileApp.handleBack, after any open
    // sheet took its turn. Older Android: Qt closes the window on Back, which lands here.
    function goBack() {
        // The screen showing steps back inside itself first (the reader's practice dock or menu, a practice session):
        // Back never leaves a screen, or the app, while there is somewhere to go back to in it (the owner's rule).
        const current = stack.currentItem
        if (current && typeof current.backInside === "function" && current.backInside()) return false
        if (stack.depth > 1) {
            stack.pop()
            return false
        }
        return win.app.backAtStart()
    }
    Connections {
        target: win.app
        function onBackRequested() {
            if (win.goBack()) win.app.exitApp()
        }
    }
    onClosing: (close) => {
        const leave = win.goBack()
        // On a phone the app goes to the background, as from the newer Androids' Back (exitApp).
        if (leave && Qt.platform.os === "android") win.app.exitApp()
        close.accepted = leave && Qt.platform.os !== "android"
    }
}
