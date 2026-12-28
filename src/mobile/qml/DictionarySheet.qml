// The Dictionary card in the page's colors: the word's whole entry, laid out like a printed dictionary. Full Definition
// opens Wiktionary; Translate With asks another engine (its answer comes in the translation sheet).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

WordSheet {
    id: sheet
    readonly property var c: app ? app.card : ({})
    signal translateRequested()
    signal settingsRequested()

    paper: theme.bg
    option: "cardSheetPct"
    resizerName: "cardResizer"
    maxShare: 0.7
    onOpened: cardHighlight.refresh()
    onClosed: if (app) app.closeCard()

    SheetHead {
        Layout.fillWidth: true
        theme: sheet.theme
        titleName: "cardTitle"
        title: sheet.c.title || ""
        small: true
        // Highlight, as on the desktop's dictionary card.
        HighlightButton {
            id: cardHighlight
            objectName: "cardHighlight"
            app: sheet.app
            theme: sheet.theme
            page: sheet.page
        }
        // Hear Pronunciation (the phone's voice for the book's language).
        IconButton {
            objectName: "cardHear"
            theme: sheet.theme
            iconName: "speaker"
            text: qsTr("Hear Pronunciation")
            visible: (sheet.c.word || "").length > 0
            onClicked: sheet.app.hear(sheet.c.word)
        }
        // Flip: the card's other side (the book's language, or the reader's), as on the desktop.
        IconButton {
            objectName: "cardFlip"
            theme: sheet.theme
            iconName: "flip"
            text: qsTr("Flip")
            visible: (sheet.c.sides || []).length > 1
            onClicked: sheet.app.flipCard()
        }
    }
    // Back to the card a word was looked up from (below).
    Label {
        objectName: "cardBack"
        visible: (sheet.c.back || "").length > 0
        text: "‹ " + qsTr("Back to %1").arg(sheet.c.back || "")
        color: sheet.theme.accent
        font.pixelSize: sheet.theme.small
        MouseArea { anchors.fill: parent; anchors.margins: -10; onClicked: sheet.app.cardBack() }
    }
    EntryView {
        Layout.fillWidth: true
        app: sheet.app
        theme: sheet.theme
        html: sheet.c.html || ""
        missing: sheet.c.missing === true
        onLookUpRequested: (word) => sheet.app.lookUpInCard(word, sheet.c.side || 0)
    }
    foot: EnginePills {
        id: engines
        width: parent ? parent.width : 0
        theme: sheet.theme
        prefix: "card"
        engines: sheet.c.engines || []
        onChosen: (provider) => {
            sheet.app.askEngine(provider)   // opens the translation sheet
            sheet.close()
        }
    }
    Flow {
        Layout.fillWidth: true
        spacing: 16
        Label {
            visible: (sheet.c.url || "").length > 0
            text: qsTr("Full Definition")
            color: sheet.theme.accent
            font.pixelSize: sheet.theme.body
            MouseArea { anchors.fill: parent; anchors.margins: -10; onClicked: sheet.app.openLink(sheet.c.url) }
        }
        // No other engine to choose: the translation sheet says why. (Not for a word of an entry: it translates the page's.)
        Label {
            objectName: "cardTranslate"
            visible: sheet.c.fromPage === true && !engines.visible
            text: qsTr("Translate")
            color: sheet.theme.accent
            font.pixelSize: sheet.theme.body
            MouseArea { anchors.fill: parent; anchors.margins: -10; onClicked: { sheet.translateRequested(); sheet.close() } }
        }
        Label {
            visible: sheet.c.offer === true
            text: qsTr("Get Definitions…")
            color: sheet.theme.accent
            font.pixelSize: sheet.theme.body
            MouseArea { anchors.fill: parent; anchors.margins: -10; onClicked: { sheet.close(); sheet.settingsRequested() } }
        }
    }
    Label {
        Layout.fillWidth: true
        text: sheet.c.source || ""
        font.pixelSize: sheet.theme.px(11)
        color: sheet.theme.muted
        wrapMode: Text.Wrap
    }
}
