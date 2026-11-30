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
    height: Math.min(content.implicitHeight + 40, (parent ? parent.height : 800) * 0.6) + bottomPadding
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
                Label {
                    visible: (sheet.r.lemma || "").length > 0
                    text: "→ " + (sheet.r.lemma || "")
                    font.family: sheet.theme.serif
                    font.pixelSize: 16
                    color: sheet.theme.muted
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
            }
            Label {
                visible: (sheet.r.partOfSpeech || "").length > 0
                text: sheet.r.partOfSpeech || ""
                font.italic: true
                font.pixelSize: sheet.theme.small
                color: sheet.theme.muted
            }
            BusyIndicator { visible: sheet.r.loading === true; running: visible; Layout.alignment: Qt.AlignHCenter }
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
