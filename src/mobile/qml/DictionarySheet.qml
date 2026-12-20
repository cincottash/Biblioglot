// The Dictionary card, sliding up from the bottom in the page's colors: the word's whole entry, laid out like a
// printed dictionary. Full Definition opens Wiktionary; Translate switches to the translation sheet.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Drawer {
    id: sheet
    property MobileApp app
    property Theme theme
    property BookPage page   // the looked-up words, for Highlight
    readonly property var c: app ? app.card : ({})
    signal translateRequested()
    signal settingsRequested()

    edge: Qt.BottomEdge
    bottomPadding: app ? app.safeBottom : 0
    width: parent ? parent.width : 400
    // As tall as its entry (at most 70% of the screen), or the height it was dragged to at its top edge (the owner's
    // request, 2026-12-10, as the translation sheet's), kept for the next card; while dragging, the finger's height.
    readonly property real screenHeight: parent ? parent.height : 800
    // The tallest it gets (the full height): its top edge a thumb's width under the status bar; `full`: at that height
    // now, for this card only (as the translation sheet's; the owner's choices, 2026-12-20; SheetResizer).
    readonly property real maxHeight: screenHeight - (app ? app.safeTop : 0) - bottomPadding - 56
    property bool full: false
    property real dragHeight: -1
    readonly property int chosenPct: app ? (app.options.cardSheetPct || 0) : 0
    // A height kept that is the full one (kept by the build before, which remembered it) counts as none.
    readonly property real keptHeight: chosenPct > 0 && screenHeight * chosenPct / 100 < maxHeight - 8 ? screenHeight * chosenPct / 100 : 0
    height: Math.min(maxHeight, dragHeight > 0 ? dragHeight
                                : full ? maxHeight
                                : keptHeight > 0 ? keptHeight
                                : Math.min(content.implicitHeight + 68, screenHeight * 0.7)) + bottomPadding
    // Only its top edge resizes or closes it: a drag on the entry scrolls it (as the translation sheet's, 2026-12-19).
    // Not interactive, so a tap outside doesn't close it by itself: the page under it gets the tap and closes it.
    interactive: false
    modal: false
    dim: true
    enter: Transition { NumberAnimation { property: "position"; to: 1.0; duration: 180; easing.type: Easing.OutCubic } }
    exit: Transition { NumberAnimation { property: "position"; to: 0.0; duration: 150; easing.type: Easing.InCubic } }
    onOpened: cardHighlight.refresh()
    onClosed: {
        full = false
        if (app) app.closeCard()
    }
    background: Rectangle {
        color: sheet.theme.bg
        radius: 14
        border.color: sheet.theme.line
        Rectangle { width: parent.width; height: 14; anchors.bottom: parent.bottom; color: sheet.theme.bg }
        // The handle: pull down here to close the card.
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
        objectName: "cardResizer"
        sheet: sheet
        app: sheet.app
        option: "cardSheetPct"
    }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: 20
        anchors.topMargin: 40   // under the top strip: its touches are the strip's
        contentWidth: width   // long lines wrap instead of running off the screen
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
                    text: sheet.c.title || ""
                    font.pixelSize: 11
                    font.letterSpacing: 1
                    color: sheet.theme.muted
                    wrapMode: Text.Wrap
                }
                // Highlight, as on the desktop's dictionary card.
                HighlightButton {
                    id: cardHighlight
                    objectName: "cardHighlight"
                    Layout.alignment: Qt.AlignTop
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
            // A word of the entry looked up, in the language of the side showing (the owner's request, 2026-12-15: a word
            // of a Spanish definition one didn't know). As on the page (the owner's request, 2026-12-16): a tap selects the
            // word, and its bar has Look Up and Copy; press and hold, then drag, for several words. Read-only text that
            // knows where a tap is.
            TextEdit {
                id: body
                objectName: "cardBody"
                Layout.fillWidth: true
                text: sheet.c.html || ""
                textFormat: TextEdit.RichText
                wrapMode: TextEdit.Wrap
                readOnly: true
                selectByMouse: false
                activeFocusOnPress: false
                color: sheet.theme.fg
                selectionColor: sheet.theme.accent
                selectedTextColor: sheet.theme.bg
                onTextChanged: deselect()
                // The word at a point: its start and end in the entry's text ({start: -1} when no word is there).
                function wordRangeAt(x, y) {
                    const all = body.getText(0, body.length)
                    const at = body.positionAt(x, y)
                    const w = sheet.app.wordAround(all, at)
                    if (w.length === 0) return {start: -1, end: -1}
                    let s = all.lastIndexOf(w, at)
                    if (s < 0 || s + w.length < at) s = all.indexOf(w, Math.max(0, at - w.length))
                    return s < 0 ? {start: -1, end: -1} : {start: s, end: s + w.length}
                }
                function selectWordAt(x, y) {
                    const r = wordRangeAt(x, y)
                    if (r.start < 0) {
                        deselect()
                        return false
                    }
                    select(r.start, r.end)
                    return true
                }
                // Over all of the entry (a drag still scrolls a long entry: the sheet's Flickable takes it over, except
                // after a press and hold, when the drag selects).
                MouseArea {
                    id: bodyTouch
                    objectName: "cardWordTap"
                    anchors.fill: parent
                    property int anchorStart: -1
                    onClicked: (mouse) => body.selectWordAt(mouse.x, mouse.y)
                    onPressAndHold: (mouse) => {
                        const r = body.wordRangeAt(mouse.x, mouse.y)
                        if (r.start < 0) return
                        anchorStart = r.start
                        body.select(r.start, r.end)
                        preventStealing = true
                        sheet.app.haptic("tick")
                    }
                    onPositionChanged: (mouse) => {
                        if (anchorStart < 0) return
                        const r = body.wordRangeAt(mouse.x, mouse.y)
                        if (r.start < 0) return
                        if (r.start >= anchorStart) body.select(anchorStart, r.end)
                        else body.select(r.start, anchorStart + 1)
                    }
                    onReleased: {
                        anchorStart = -1
                        preventStealing = false
                    }
                    onCanceled: {
                        anchorStart = -1
                        preventStealing = false
                    }
                }
                // The selection's bar: Look Up (its own entry) and Copy.
                Rectangle {
                    id: wordBar
                    objectName: "cardWordBar"
                    visible: body.selectedText.trim().length > 0
                    z: 5
                    readonly property rect at: visible ? body.positionToRectangle(body.selectionEnd) : Qt.rect(0, 0, 0, 0)
                    x: Math.max(0, Math.min(body.width - width, body.positionToRectangle(body.selectionStart).x - 8))
                    y: at.y + at.height + 6
                    width: barRow.implicitWidth + 8
                    height: barRow.implicitHeight + 8
                    radius: 12
                    color: sheet.theme.pop
                    border.color: sheet.theme.line
                    Row {
                        id: barRow
                        anchors.centerIn: parent
                        spacing: 2
                        Button {
                            objectName: "cardWordLookUp"
                            text: qsTr("Look Up")
                            highlighted: true
                            onClicked: {
                                const w = body.selectedText.replace(/\s+/g, " ").trim()
                                body.deselect()
                                if (w.length > 0) sheet.app.lookUpInCard(w, sheet.c.side || 0)
                            }
                        }
                        Button {
                            objectName: "cardWordCopy"
                            text: qsTr("Copy")
                            flat: true
                            onClicked: {
                                body.copy()
                                body.deselect()
                            }
                        }
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                // Room under the entry for the selection's bar.
                Layout.topMargin: wordBar.visible ? wordBar.height : 0
                text: qsTr("Tap a word of the entry to select it, then Look Up for its own entry. Press and hold, then drag, for several words.")
                color: sheet.theme.muted
                font.pixelSize: 12
                wrapMode: Text.Wrap
            }
            RowLayout {
                spacing: 16
                Label {
                    visible: (sheet.c.url || "").length > 0
                    text: qsTr("Full Definition")
                    color: sheet.theme.accent
                    font.pixelSize: sheet.theme.body
                    MouseArea { anchors.fill: parent; anchors.margins: -10; onClicked: sheet.app.openLink(sheet.c.url) }
                }
                Label {
                    text: qsTr("Translate")
                    color: sheet.theme.accent
                    font.pixelSize: sheet.theme.body
                    MouseArea { anchors.fill: parent; anchors.margins: -10; onClicked: { sheet.close(); sheet.translateRequested() } }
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
                font.pixelSize: 11
                color: sheet.theme.muted
                wrapMode: Text.Wrap
            }
        }
    }
}
