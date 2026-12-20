// The answer to a long press, sliding up from the bottom: the word, its dictionary form, the English meaning in
// this sentence, other meanings and the Spanish definition. Translate Sentence looks up the whole sentence.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Drawer {
    id: sheet
    property MobileApp app
    property Theme theme
    property BookPage page
    readonly property var r: app ? app.lookup : ({})

    edge: Qt.BottomEdge
    bottomPadding: app ? app.safeBottom : 0
    width: parent ? parent.width : 400
    // As tall as its answer (at most 60% of the screen), or the height it was dragged to at its top edge (the owner's
    // request, 2026-12-06), kept for the next lookup; while dragging, the finger's height.
    readonly property real screenHeight: parent ? parent.height : 800
    // The tallest it gets (the full height): its top edge a thumb's width under the status bar, clear of Android's own
    // pull-down (the owner's choice, 2026-12-20; SheetResizer). `full`: at that height now, by the arrow, a flick up or
    // a drag all the way up, for this sheet only: the next one opens at its usual height.
    readonly property real maxHeight: screenHeight - (app ? app.safeTop : 0) - bottomPadding - 56
    property bool full: false
    property real dragHeight: -1
    readonly property int chosenPct: app ? (app.options.lookupSheetPct || 0) : 0
    // A height kept that is the full one (kept by the build before, which remembered it) counts as none.
    readonly property real keptHeight: chosenPct > 0 && screenHeight * chosenPct / 100 < maxHeight - 8 ? screenHeight * chosenPct / 100 : 0
    height: Math.min(maxHeight, dragHeight > 0 ? dragHeight
                                : full ? maxHeight
                                : keptHeight > 0 ? keptHeight
                                : Math.min(content.implicitHeight + 60, screenHeight * 0.6)) + bottomPadding
    onClosed: full = false
    // Only its top edge resizes or closes it: a drag on the text scrolls it (the Drawer's own drag closed the sheet,
    // the owner's report, 2026-12-19). A Drawer that isn't interactive doesn't close on a tap outside, so the page
    // under it gets the tap and closes it (ReaderPage; a swipe there doesn't turn the page while a sheet is up).
    interactive: false
    modal: false
    dim: true
    enter: Transition { NumberAnimation { property: "position"; to: 1.0; duration: 180; easing.type: Easing.OutCubic } }
    exit: Transition { NumberAnimation { property: "position"; to: 0.0; duration: 150; easing.type: Easing.InCubic } }
    onOpened: highlightButton.refresh()
    // Closed while asking: the question stops instead of going on unseen (the owner's request, 2026-12-16). As the
    // closing begins, not when it has ended: by then the next lookup may be on its way, and it would be stopped.
    onAboutToHide: if (app) app.cancelLookup()
    // A new lookup while the sheet is open: Highlight for its words. Stopped with nothing to show: the sheet closes.
    Connections {
        target: sheet.app
        function onLookupChanged() {
            if (sheet.r.loading === true) highlightButton.refresh()
            if ((sheet.r.text || "").length === 0 && sheet.opened) sheet.close()
        }
    }
    background: Rectangle {
        color: sheet.theme.pop
        radius: 14
        border.color: sheet.theme.line
        Rectangle { width: parent.width; height: 14; anchors.bottom: parent.bottom; color: sheet.theme.pop }
        // The handle: pull down here to close the sheet (the owner's request, 2026-11-27).
        Rectangle {
            objectName: "sheetHandle"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: 18   // in the middle of the top strip (SheetResizer), level with its arrow
            width: 40
            height: 4
            radius: 2
            color: sheet.theme.muted
            opacity: 0.5
        }
    }

    // The top strip (the bar and the arrow): any height, a flick up or the arrow for the full height, a flick down
    // closes it.
    SheetResizer {
        id: resizer
        objectName: "sheetResizer"
        sheet: sheet
        app: sheet.app
        option: "lookupSheetPct"
    }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: 20
        anchors.topMargin: 40   // under the top strip: its touches are the strip's, never the word's buttons'
        // The sheet's width, whatever the lines: a long definition wraps instead of running off the screen.
        contentWidth: width
        contentHeight: content.implicitHeight
        flickableDirection: Flickable.VerticalFlick
        clip: true
        ColumnLayout {
            id: content
            width: flick.width
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: sheet.r.text || ""
                    wrapMode: Text.Wrap
                    maximumLineCount: sheet.r.explain === true ? 5 : 3
                    elide: Text.ElideRight
                    font.family: sheet.theme.serif
                    font.pixelSize: sheet.r.isWord === true ? 20 : 17
                    font.weight: Font.DemiBold
                    color: sheet.theme.fg
                }
                // Highlight (as on the desktop's translation pop-up): not for Explain This Sentence (not words to keep).
                HighlightButton {
                    id: highlightButton
                    objectName: "lookupHighlight"
                    Layout.alignment: Qt.AlignTop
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
            // Its dictionary form, on a line of its own: beside the word it left a long word too little room, and the
            // word broke in the middle ("acontec / imiento / s", found in the README's pictures, 2026-12-06).
            Label {
                objectName: "lookupLemma"
                Layout.fillWidth: true
                Layout.topMargin: -6
                visible: (sheet.r.lemma || "").length > 0
                text: "→ " + (sheet.r.lemma || "")
                wrapMode: Text.Wrap
                font.family: sheet.theme.serif
                font.pixelSize: 16
                color: sheet.theme.muted
            }
            Label {
                visible: (sheet.r.partOfSpeech || "").length > 0
                text: sheet.r.partOfSpeech || ""
                font.italic: true
                font.pixelSize: sheet.theme.small
                color: sheet.theme.muted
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
            BusyIndicator { visible: sheet.r.loading === true; running: visible; Layout.alignment: Qt.AlignHCenter }
            // Explain This Sentence or Ask Gemini waiting for Gemini (as on the desktop): the seconds, and after a while
            // that Google is slow (a busy model keeps a question about 35 s before answering it; the owner's report,
            // 2026-12-09).
            Label {
                id: waiting
                objectName: "lookupWaiting"
                property int secs: 0
                Layout.fillWidth: true
                visible: sheet.r.loading === true && (sheet.r.explain === true || sheet.r.gemini === true) && secs >= 3
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Asking Gemini… %1 s").arg(secs) + (secs >= 10 ? "\n" + qsTr("Google is busy right now: an answer can take up to a minute.") : "")
                font.pixelSize: sheet.theme.small
                color: sheet.theme.muted
                Timer {
                    interval: 1000
                    repeat: true
                    running: sheet.r.loading === true && (sheet.r.explain === true || sheet.r.gemini === true)
                    onRunningChanged: waiting.secs = 0
                    onTriggered: waiting.secs += 1
                }
            }
            // Stop while asking (the owner's request, 2026-12-16): after Ask Gemini, the answer from before again.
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
                font.pixelSize: 18
                color: sheet.theme.fg
            }
            Label {
                Layout.fillWidth: true
                visible: (sheet.r.translation || "").length > 0
                text: sheet.r.translation || ""
                wrapMode: Text.Wrap
                font.pixelSize: 18
                color: sheet.theme.fg
            }
            // Explain This Sentence: the notes on its grammar and idioms (as on the desktop).
            Label {
                Layout.topMargin: 6
                visible: sheet.r.explain === true && (sheet.r.explanation || []).length > 0
                text: qsTr("HOW IT WORKS")
                font.pixelSize: 12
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
                visible: (sheet.r.alternatives || "").length > 0
                text: qsTr("Also: %1").arg(sheet.r.alternatives || "")
                wrapMode: Text.Wrap
                font.pixelSize: sheet.theme.small
                color: sheet.theme.muted
            }
            Label {
                Layout.fillWidth: true
                visible: (sheet.r.definition || "").length > 0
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
            // Where the answer came from, on its own line; the buttons below it, on as many lines as they need.
            Label {
                objectName: "lookupSource"
                Layout.fillWidth: true
                Layout.topMargin: 6
                visible: text.length > 0
                text: sheet.r.source || ""
                wrapMode: Text.Wrap
                font.pixelSize: 11
                color: sheet.theme.muted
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
                // An AI's answer can be reported (Google Play's AI-generated content policy): a new GitHub issue,
                // filled in, opens in the browser; nothing is sent until it is submitted there.
                Button {
                    objectName: "reportAnswer"
                    visible: sheet.r.ai === true && sheet.r.loading !== true
                    flat: true
                    text: qsTr("Report")
                    onClicked: sheet.app.reportAnswer()
                }
                // Another engine answered (or none did) while Gemini is kept for Explain This Sentence: the same
                // words asked of Gemini (the owner's request, 2026-11-28).
                // After Gemini answered: Show Original (the first answer again) and Show Gemini, without asking again.
                Button {
                    objectName: "askGemini"
                    visible: (sheet.r.askGemini === true || (sheet.r.geminiButton || "").length > 0) && sheet.r.loading !== true
                    flat: true
                    text: sheet.r.geminiButton === "original" ? qsTr("Show Original")
                        : sheet.r.geminiButton === "gemini" ? qsTr("Show Gemini")
                        : qsTr("Ask Gemini")
                    onClicked: sheet.app.askGemini()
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
            }
        }
    }
}
