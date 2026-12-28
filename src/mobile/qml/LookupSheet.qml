// The answer to a lookup. A word: its whole entry at once, as the desktop's card (the owner's request, 2026-12-28); a
// phrase or a sentence: its translation. Translate With asks another engine; Translate Sentence looks up the whole
// sentence.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

WordSheet {
    id: sheet
    readonly property var r: app ? app.lookup : ({})
    // A word's entry: its sides (the reader's language first, then the book's: Flip).
    readonly property var entry: r.entry || []
    property int face: 0
    readonly property var shown: entry.length > 0 ? entry[Math.min(face, entry.length - 1)] : ({})
    readonly property bool hasEntry: entry.length > 0
    signal entryWordRequested()   // a word of the entry has its Dictionary card ready (app.card)
    signal settingsRequested()

    option: "lookupSheetPct"
    resizerName: "sheetResizer"
    maxShare: hasEntry ? 0.7 : 0.6   // an entry as tall as the Dictionary card's
    onOpened: highlightButton.refresh()
    // Closed while asking: the question stops instead of going on unseen (the owner's request, 2026-12-16). As the
    // closing begins, not when it has ended: by then the next lookup may be on its way, and it would be stopped.
    onAboutToHide: if (app) app.cancelLookup()
    // A new lookup while the sheet is open: Highlight for its words. Stopped with nothing to show: the sheet closes.
    Connections {
        target: sheet.app
        function onLookupChanged() {
            sheet.face = 0
            if (sheet.r.loading === true) highlightButton.refresh()
            if ((sheet.r.text || "").length === 0 && sheet.opened) sheet.close()
        }
    }

    // The word asked; with its entry below (which has the word), the dictionary's name.
    SheetHead {
        Layout.fillWidth: true
        theme: sheet.theme
        titleName: "lookupTitle"
        title: sheet.hasEntry ? (sheet.shown.title || "") : (sheet.r.text || "")
        small: sheet.hasEntry
        size: sheet.r.isWord === true ? 20 : 17
        lines: sheet.r.explain === true ? 5 : 3
        // Highlight (as on the desktop's translation pop-up): not for Explain This Sentence (not words to keep).
        HighlightButton {
            id: highlightButton
            objectName: "lookupHighlight"
            app: sheet.app
            theme: sheet.theme
            page: sheet.page
            visible: sheet.r.explain !== true && page !== null && (page.hasSelection || done)
        }
        // Hear Pronunciation: the word in the phone's voice for the book's language.
        IconButton {
            objectName: "lookupHear"
            theme: sheet.theme
            iconName: "speaker"
            text: qsTr("Hear Pronunciation")
            visible: sheet.r.isWord === true && (sheet.r.text || "").length > 0
            onClicked: sheet.app.hear(sheet.r.text)
        }
        // Beside it: its settings (speed, volume, voice), opened in the sheet (the owner's request, 2026-12-06).
        IconButton {
            id: voiceButton
            objectName: "lookupVoiceOptions"
            theme: sheet.theme
            iconName: "tune"
            text: qsTr("Read Aloud Settings")
            visible: sheet.r.isWord === true && (sheet.r.text || "").length > 0
            iconColor: voiceOptions.visible ? sheet.theme.accent : sheet.theme.fg
            onClicked: voiceOptions.open = !voiceOptions.open
        }
        // Flip: the entry in the book's language, and back (as the Dictionary card's).
        IconButton {
            objectName: "lookupFlip"
            theme: sheet.theme
            iconName: "flip"
            text: qsTr("Flip")
            visible: sheet.entry.length > 1
            onClicked: sheet.face = 1 - sheet.face
        }
    }
    // The read-aloud settings: the same as Settings › Audio, for the book's language.
    // (With Read Words Aloud When Translated, turned off here too: the owner's request, 2026-12-16.)
    VoiceSettings {
        id: voiceOptions
        objectName: "lookupVoiceSettings"
        app: sheet.app
        theme: sheet.theme
        open: false
        language: sheet.app ? sheet.app.bookLanguage() : ""
        prefix: "lookupVoice"
        autoName: "lookupReadAloud"
        Layout.fillWidth: true
        visible: open && voiceButton.visible
    }
    // Stop, Go Back or a time-out: which answer this is ("Gemini was stopped. The earlier answer:").
    Label {
        objectName: "lookupNotice"
        Layout.fillWidth: true
        visible: (sheet.r.notice || "").length > 0
        text: sheet.r.notice || ""
        wrapMode: Text.Wrap
        font.pixelSize: sheet.theme.small
        color: sheet.theme.accent
    }
    EntryView {
        Layout.fillWidth: true
        visible: sheet.hasEntry
        app: sheet.app
        theme: sheet.theme
        prefix: "lookup"
        html: sheet.shown.html || ""
        missing: sheet.shown.missing === true
        onLookUpRequested: (word) => { if (sheet.app.lookUpInEntry(word, sheet.shown.language || "")) sheet.entryWordRequested() }
    }
    // Without an entry (a phrase, a sentence): its dictionary form, on a line of its own: beside the word it left a long
    // word too little room, and the word broke in the middle ("acontec / imiento / s", found in the README's pictures,
    // 2026-12-06).
    Label {
        objectName: "lookupLemma"
        Layout.fillWidth: true
        Layout.topMargin: -6
        visible: !sheet.hasEntry && (sheet.r.lemma || "").length > 0
        text: "→ " + (sheet.r.lemma || "")
        wrapMode: Text.Wrap
        font.family: sheet.theme.serif
        font.pixelSize: sheet.theme.px(16)
        color: sheet.theme.muted
    }
    Label {
        visible: !sheet.hasEntry && (sheet.r.partOfSpeech || "").length > 0
        text: sheet.r.partOfSpeech || ""
        font.italic: true
        font.pixelSize: sheet.theme.small
        color: sheet.theme.muted
    }
    BusyIndicator { visible: sheet.r.loading === true; running: visible; Layout.alignment: Qt.AlignHCenter }
    // Explain This Sentence or an engine chosen in Translate With (as on the desktop): the seconds, and after a while
    // that Google is slow (a busy model keeps a question about 35 s before answering it; the owner's report,
    // 2026-12-09).
    Label {
        id: waiting
        objectName: "lookupWaiting"
        property int secs: 0
        readonly property bool counts: sheet.r.loading === true && (sheet.r.explain === true || (sheet.r.asking || "").length > 0)
        Layout.fillWidth: true
        visible: counts && secs >= 3
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: qsTr("Asking %1… %2 s").arg(sheet.r.asking || "Gemini").arg(secs)
              + (secs >= 10 && (sheet.r.explain === true || sheet.r.gemini === true) ? "\n" + qsTr("Google is busy right now: an answer can take up to a minute.") : "")
        font.pixelSize: sheet.theme.small
        color: sheet.theme.muted
        Timer {
            interval: 1000
            repeat: true
            running: waiting.counts
            onRunningChanged: waiting.secs = 0
            onTriggered: waiting.secs += 1
        }
    }
    // Stop while asking (the owner's request, 2026-12-16): after Translate With, the answer from before again.
    Button {
        objectName: "lookupStop"
        visible: sheet.r.loading === true
        Layout.alignment: Qt.AlignHCenter
        text: qsTr("Stop")
        onClicked: sheet.app.stopLookup()
    }
    // A question that didn't come back: what happened, then Retry and Go Back (below).
    Label {
        objectName: "lookupFailTitle"
        Layout.fillWidth: true
        visible: sheet.r.failed === true
        text: sheet.r.failTitle || ""
        wrapMode: Text.Wrap
        font.pixelSize: sheet.theme.px(18)
        color: sheet.theme.fg
    }
    Label {
        objectName: "lookupTranslation"
        Layout.fillWidth: true
        visible: !sheet.hasEntry && (sheet.r.translation || "").length > 0
        text: sheet.r.translation || ""
        wrapMode: Text.Wrap
        font.pixelSize: sheet.theme.px(18)
        color: sheet.theme.fg
    }
    // Explain This Sentence: the notes on its grammar and idioms (as on the desktop).
    Label {
        Layout.topMargin: 6
        visible: sheet.r.explain === true && (sheet.r.explanation || []).length > 0
        text: qsTr("HOW IT WORKS")
        font.pixelSize: sheet.theme.px(12)
        font.weight: Font.DemiBold
        font.letterSpacing: 1
        color: sheet.theme.muted
    }
    Repeater {
        model: sheet.r.explain === true ? (sheet.r.explanation || []) : []
        delegate: Label {
            required property var modelData
            Layout.fillWidth: true
            text: "• " + modelData
            wrapMode: Text.Wrap
            font.pixelSize: sheet.theme.body
            color: sheet.theme.fg
        }
    }
    Label {
        Layout.fillWidth: true
        visible: !sheet.hasEntry && (sheet.r.alternatives || "").length > 0
        text: qsTr("Also: %1").arg(sheet.r.alternatives || "")
        wrapMode: Text.Wrap
        font.pixelSize: sheet.theme.small
        color: sheet.theme.muted
    }
    Label {
        Layout.fillWidth: true
        visible: !sheet.hasEntry && (sheet.r.definition || "").length > 0
        text: sheet.r.definition || ""
        wrapMode: Text.Wrap
        font.family: sheet.theme.serif
        font.italic: true
        font.pixelSize: sheet.theme.body
        color: sheet.theme.fg
    }
    Label {
        Layout.fillWidth: true
        visible: (sheet.r.inSentence || "").length > 0 && sheet.r.isWord === true
        text: sheet.r.inSentence || ""
        wrapMode: Text.Wrap
        font.pixelSize: sheet.theme.small
        color: sheet.theme.muted
    }
    Label {
        Layout.fillWidth: true
        visible: (sheet.r.note || "").length > 0
        text: sheet.r.note || ""
        wrapMode: Text.Wrap
        font.pixelSize: sheet.theme.small
        color: sheet.theme.muted
    }
    Label {
        Layout.fillWidth: true
        visible: (sheet.r.nothing || "").length > 0
        text: sheet.r.nothing || ""
        wrapMode: Text.Wrap
        font.pixelSize: sheet.theme.small
        color: sheet.theme.fg
    }
    foot: EnginePills {
        width: parent ? parent.width : 0
        theme: sheet.theme
        prefix: "lookup"
        engines: sheet.r.loading === true ? [] : (sheet.r.engines || [])
        onChosen: (provider) => sheet.app.askEngine(provider)
    }
    Flow {
        objectName: "lookupButtons"
        Layout.fillWidth: true
        spacing: 8
        Button {
            objectName: "lookupRetry"
            visible: sheet.r.failed === true
            highlighted: true
            text: qsTr("Retry")
            onClicked: sheet.app.retryLookup()
        }
        Button {
            objectName: "lookupGoBack"
            visible: sheet.r.failed === true && sheet.r.canGoBack === true
            text: qsTr("Go Back")
            onClicked: sheet.app.backToFirstAnswer("")
        }
        Button {
            objectName: "lookupTranslateSentence"
            visible: sheet.r.isWord === true && sheet.r.loading !== true
            text: qsTr("Translate Sentence")
            onClicked: {
                sheet.page.selectSentence()
                sheet.app.lookUp(sheet.page)
            }
        }
        // The entry on Wiktionary, in the browser (as the Dictionary card's).
        Button {
            objectName: "lookupFullDefinition"
            visible: (sheet.shown.url || "").length > 0 && sheet.r.loading !== true
            flat: true
            text: qsTr("Full Definition")
            onClicked: sheet.app.openLink(sheet.shown.url)
        }
        Button {
            objectName: "lookupGetDefinitions"
            visible: sheet.shown.offer === true && sheet.r.loading !== true
            flat: true
            text: qsTr("Get Definitions…")
            onClicked: { sheet.close(); sheet.settingsRequested() }
        }
        // An AI's answer can be reported (Google Play's AI-generated content policy): a new GitHub issue,
        // filled in, opens in the browser; nothing is sent until it is submitted there.
        Button {
            objectName: "reportAnswer"
            visible: sheet.r.ai === true && sheet.r.loading !== true
            flat: true
            text: qsTr("Report")
            onClicked: sheet.app.reportAnswer()
        }
    }
    // Where the answer came from.
    Label {
        objectName: "lookupSource"
        Layout.fillWidth: true
        visible: text.length > 0
        text: sheet.hasEntry ? (sheet.shown.source || sheet.r.source || "") : (sheet.r.source || "")
        wrapMode: Text.Wrap
        font.pixelSize: sheet.theme.px(11)
        color: sheet.theme.muted
    }
}
