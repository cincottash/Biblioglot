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
    property real dragHeight: -1
    readonly property int chosenPct: app ? (app.options.lookupSheetPct || 0) : 0
    height: (dragHeight > 0 ? dragHeight
             : chosenPct > 0 ? screenHeight * chosenPct / 100
             : Math.min(content.implicitHeight + 40, screenHeight * 0.6)) + bottomPadding
    interactive: opened
    onOpened: highlightButton.refresh()
    // A new lookup while the sheet is open: Highlight for its words.
    Connections {
        target: sheet.app
        function onLookupChanged() {
            if (sheet.r.loading === true) highlightButton.refresh()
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
            anchors.topMargin: 8
            width: 40
            height: 4
            radius: 2
            color: sheet.theme.muted
            opacity: 0.5
        }
    }

    // The top edge (the handle): pull up for a taller sheet, down for a shorter one; pulled down past a fifth of the
    // screen, the sheet closes.
    MouseArea {
        id: resizer
        objectName: "sheetResizer"
        z: 5
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 26
        preventStealing: true
        // A double tap: as tall as its answer again.
        onDoubleClicked: { sheet.dragHeight = -1; sheet.app.setOption("lookupSheetPct", 0) }
        property real startY: 0
        property real startHeight: 0
        onPressed: (mouse) => {
            startY = mapToItem(null, mouse.x, mouse.y).y
            startHeight = sheet.height - sheet.bottomPadding
        }
        onPositionChanged: (mouse) => {
            const dy = mapToItem(null, mouse.x, mouse.y).y - startY
            sheet.dragHeight = Math.max(80, Math.min(sheet.screenHeight * 0.92, startHeight - dy))
        }
        onReleased: {
            const h = sheet.dragHeight
            sheet.dragHeight = -1
            if (h < 0) return   // a tap
            if (h < sheet.screenHeight * 0.2) { sheet.close(); return }
            sheet.app.setOption("lookupSheetPct", Math.round(h * 100 / sheet.screenHeight))
        }
        onCanceled: sheet.dragHeight = -1
    }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: 20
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
            ColumnLayout {
                id: voiceOptions
                objectName: "lookupVoiceSettings"
                property bool open: false
                readonly property string language: sheet.app ? sheet.app.bookLanguage() : ""
                Layout.fillWidth: true
                visible: open && voiceButton.visible
                spacing: 2
                Label {
                    text: qsTr("Speed: %1").arg(voSpeed.value === 0 ? qsTr("Normal") : (voSpeed.value > 0 ? "+" : "") + Math.round(voSpeed.value) + " %")
                    font.pixelSize: sheet.theme.small
                    color: sheet.theme.muted
                }
                Slider {
                    id: voSpeed
                    objectName: "lookupVoiceSpeed"
                    Layout.fillWidth: true
                    from: -100; to: 100; stepSize: 10
                    value: sheet.app ? (sheet.app.options.speechRate || 0) : 0
                    onMoved: sheet.app.setOption("speechRate", Math.round(value))
                }
                Label {
                    text: qsTr("Volume: %1 %").arg(Math.round(voVolume.value))
                    font.pixelSize: sheet.theme.small
                    color: sheet.theme.muted
                }
                Slider {
                    id: voVolume
                    objectName: "lookupVoiceVolume"
                    Layout.fillWidth: true
                    from: 0; to: 100; stepSize: 1
                    value: sheet.app && sheet.app.options.speechVolume !== undefined ? sheet.app.options.speechVolume : 100
                    onMoved: sheet.app.setOption("speechVolume", Math.round(value))
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: voiceOptions.language.length > 0
                    Label { text: qsTr("Voice"); font.pixelSize: sheet.theme.small; color: sheet.theme.muted }
                    ComboBox {
                        objectName: "lookupVoice"
                        Layout.fillWidth: true
                        textRole: "detail"
                        valueRole: "name"
                        model: { if (!sheet.app || !voiceOptions.open) return []; sheet.app.voicesRevision; return sheet.app.voicesFor(voiceOptions.language) }
                        currentIndex: { const v = sheet.app ? sheet.app.voiceFor(voiceOptions.language) : ""; for (let i = 0; i < count; ++i) if (model[i].name === v) return i; return 0 }
                        onActivated: (i) => sheet.app.setVoice(voiceOptions.language, model[i].name)
                    }
                }
                // Turned off here too, beside the speed and the volume (the owner's request, 2026-12-16).
                Switch {
                    objectName: "lookupReadAloud"
                    Layout.fillWidth: true
                    text: qsTr("Read Words Aloud When Translated")
                    checked: sheet.app ? sheet.app.options.readWordsAloud === true : false
                    onToggled: sheet.app.setOption("readWordsAloud", checked)
                }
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
            BusyIndicator { visible: sheet.r.loading === true; running: visible; Layout.alignment: Qt.AlignHCenter }
            // Explain This Sentence waiting for Gemini (as on the desktop): the seconds, and after a while that Google is
            // slow (a busy model keeps a question about 35 s before answering it; the owner's report, 2026-12-09).
            Label {
                id: waiting
                objectName: "lookupWaiting"
                property int secs: 0
                Layout.fillWidth: true
                visible: sheet.r.loading === true && sheet.r.explain === true && secs >= 3
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Asking Gemini… %1 s").arg(secs) + (secs >= 10 ? "\n" + qsTr("Google is busy right now: an answer can take up to a minute.") : "")
                font.pixelSize: sheet.theme.small
                color: sheet.theme.muted
                Timer {
                    interval: 1000
                    repeat: true
                    running: sheet.r.loading === true && sheet.r.explain === true
                    onRunningChanged: waiting.secs = 0
                    onTriggered: waiting.secs += 1
                }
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
