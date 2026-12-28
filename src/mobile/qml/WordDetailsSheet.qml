// Word Details on the phone (the owner's request, 2026-12-11, as the desktop's: "a new window all about that one
// particular word with its meaning or multiple meanings and its use in context and the full sentence from across all the
// books that I highlighted it in. What it means in those different contexts, etc. Just all the information on a one
// page"): the word, its meanings, every place book by book (the whole sentence with the word in bold, its meaning there,
// the sentence in the reader's language, Go to This Place), how often it was looked up and its decks; Star, Change
// Meaning, Start Over and Delete below. Opened from a word's menu in the Word List (Word Details).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Popup {
    id: sheet
    objectName: "wordDetails"
    property MobileApp app
    property Theme theme
    property int wordId: 0
    property var d: ({})
    signal changeMeaningRequested(int id, string headword, string meaning)
    signal placeOpened()   // a place chosen: the book shows it (the Word List closes)

    // The whole screen (not under the Word List's own header), below the status bar.
    parent: Overlay.overlay
    x: 0
    y: 0
    width: parent ? parent.width : 400
    height: parent ? parent.height : 800
    modal: true
    padding: 0
    topPadding: app ? app.safeTop : 0
    leftPadding: app ? app.safeLeft : 0
    rightPadding: app ? app.safeRight : 0
    closePolicy: Popup.CloseOnEscape

    function openFor(id) {
        wordId = id
        d = app.wordDetails(id)
        flick.contentY = 0
        open()
    }
    // Changed meanwhile (a meaning chosen, a run, a sync): shown as it is now; gone: closed.
    Connections {
        target: sheet.app
        function onWordsChanged() {
            if (!sheet.opened) return
            sheet.d = sheet.app.wordDetails(sheet.wordId)
            if (!sheet.d.id) sheet.close()
        }
    }

    background: Rectangle { color: sheet.theme.bg }

    component SectionTitle: Label {
        Layout.topMargin: 12
        font.pixelSize: sheet.theme.px(12)
        font.weight: Font.DemiBold
        font.letterSpacing: 1
        color: sheet.theme.muted
    }
    component Text14: Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        font.pixelSize: sheet.theme.body
        color: sheet.theme.fg
    }

    contentItem: ColumnLayout {
        spacing: 0
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            color: sheet.theme.surface
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 4
                BarButton { objectName: "wordDetailsBack"; text: qsTr("‹ Back"); theme: sheet.theme; onClicked: sheet.close() }
                Label {
                    text: qsTr("Word Details")
                    font.pixelSize: sheet.theme.title
                    font.weight: Font.DemiBold
                    color: sheet.theme.fg
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: sheet.theme.line }
        }
        Flickable {
            id: flick
            objectName: "wordDetailsFlick"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: width
            contentHeight: body.implicitHeight + 32
            flickableDirection: Flickable.VerticalFlick
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            ColumnLayout {
                id: body
                x: 20
                y: 16
                width: flick.width - 40
                spacing: 6
                // The word, its dictionary form, part of speech and language.
                Label {
                    objectName: "wdWord"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: sheet.d.text || ""
                    font.family: sheet.theme.serif
                    font.pixelSize: sheet.theme.px(28)
                    font.weight: Font.DemiBold
                    color: sheet.theme.fg
                }
                Label {
                    objectName: "wdDetail"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    font.pixelSize: sheet.theme.small
                    color: sheet.theme.muted
                    text: {
                        const parts = []
                        if (sheet.d.lemma) parts.push(qsTr("Dictionary form: %1").arg(sheet.d.lemma))
                        if (sheet.d.about) parts.push(sheet.d.about)
                        if (sheet.d.starred === true) parts.push(qsTr("★ Starred"))
                        return parts.join(" · ")
                    }
                }
                // Its meanings: the one shown (the flashcard's), then the others.
                SectionTitle { text: qsTr("MEANING") }
                Text14 {
                    objectName: "wdMeaning"
                    text: (sheet.d.meaning || "") !== "" ? sheet.d.meaning : qsTr("No meaning yet: Change Meaning gives it one.")
                    font.pixelSize: sheet.theme.px(19)
                    color: (sheet.d.meaning || "") !== "" ? sheet.theme.fg : sheet.theme.muted
                }
                Text14 { visible: sheet.d.edited === true; text: qsTr("Chosen by hand."); color: sheet.theme.muted; font.pixelSize: sheet.theme.small }
                SectionTitle {
                    readonly property int n: (sheet.d.others || []).length
                    visible: n > 0
                    text: n === 1 ? qsTr("1 OTHER MEANING") : qsTr("%1 OTHER MEANINGS").arg(n)
                }
                Text14 {
                    objectName: "wdOthers"
                    visible: (sheet.d.others || []).length > 0
                    text: (sheet.d.others || []).map(function(m) { return "• " + m }).join("\n")
                }
                SectionTitle { visible: (sheet.d.definition || "") !== ""; text: qsTr("DEFINITION") }
                Text14 { objectName: "wdDefinition"; visible: (sheet.d.definition || "") !== ""; text: sheet.d.definition || "" }
                SectionTitle { visible: (sheet.d.note || "") !== "" || (sheet.d.userNote || "") !== ""; text: qsTr("NOTES") }
                Text14 { visible: (sheet.d.note || "") !== ""; text: sheet.d.note || "" }
                Text14 { visible: (sheet.d.userNote || "") !== ""; text: qsTr("Your note: %1").arg(sheet.d.userNote || "") }

                // Every place it was read in, book by book: the whole sentence, what it means there, its translation.
                SectionTitle { text: qsTr("IN CONTEXT") }
                Text14 {
                    objectName: "wdPlacesCount"
                    color: sheet.theme.muted
                    font.pixelSize: sheet.theme.small
                    readonly property int n: (sheet.d.places || []).length
                    readonly property int b: sheet.d.booksCount || 0
                    text: n === 0 ? qsTr("No place in a book was kept for this word.")
                                  : qsTr("Read in %1, in %2.").arg(n === 1 ? qsTr("1 place") : qsTr("%1 places").arg(n))
                                                                .arg(b === 1 ? qsTr("1 book") : qsTr("%1 books").arg(b))
                }
                Text14 {
                    objectName: "wdEarlier"
                    visible: sheet.d.earlier === true
                    color: sheet.theme.muted
                    font.pixelSize: sheet.theme.small
                    text: qsTr("Earlier lookups: no place kept.")
                }
                Text14 {
                    objectName: "wdContextNote"
                    visible: (sheet.d.notAsked || 0) > 0
                    color: sheet.theme.muted
                    font.pixelSize: sheet.theme.small
                    text: qsTr("Redefine in Context (in the Word List) finds what the word means in the sentences not asked yet.")
                }
                Repeater {
                    model: sheet.d.places || []
                    delegate: ColumnLayout {
                        id: place
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 6
                        Label {
                            objectName: "wdBook"
                            visible: place.modelData.firstOfBook === true
                            Layout.fillWidth: true
                            Layout.topMargin: 8
                            wrapMode: Text.Wrap
                            text: place.modelData.book
                            font.pixelSize: sheet.theme.body
                            font.weight: Font.DemiBold
                            color: sheet.theme.fg
                        }
                        Rectangle {
                            objectName: "wdPlace"
                            Layout.fillWidth: true
                            implicitHeight: card.implicitHeight + 20
                            radius: 12
                            color: sheet.theme.surface
                            border.color: sheet.theme.line
                            ColumnLayout {
                                id: card
                                x: 14
                                y: 10
                                width: parent.width - 28
                                spacing: 4
                                Label {
                                    visible: place.modelData.where !== ""
                                    text: place.modelData.where
                                    font.pixelSize: sheet.theme.px(12)
                                    color: sheet.theme.muted
                                }
                                Label {
                                    objectName: "wdPlaceSentence"
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    textFormat: place.modelData.hasSentence ? Text.StyledText : Text.PlainText
                                    text: place.modelData.hasSentence ? place.modelData.sentence : qsTr("No sentence was kept for this place.")
                                    font.family: place.modelData.hasSentence ? sheet.theme.serif : ""
                                    font.pixelSize: place.modelData.hasSentence ? 17 : sheet.theme.small
                                    color: place.modelData.hasSentence ? sheet.theme.fg : sheet.theme.muted
                                }
                                Label {
                                    objectName: "wdPlaceMeaning"
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    visible: place.modelData.meaning !== "" || !place.modelData.asked
                                    textFormat: Text.StyledText
                                    font.pixelSize: sheet.theme.small
                                    color: place.modelData.meaning !== "" ? sheet.theme.fg : sheet.theme.muted
                                    text: place.modelData.meaning !== ""
                                          ? qsTr("Meaning here: <b>%1</b>").arg(place.modelData.meaning.replace(/&/g, "&amp;").replace(/</g, "&lt;"))
                                            + (place.modelData.pos !== "" ? " · " + place.modelData.pos : "")
                                          : qsTr("Meaning here: not asked yet")
                                }
                                Label {
                                    objectName: "wdPlaceTranslation"
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    visible: place.modelData.translation !== ""
                                    text: place.modelData.translation
                                    font.italic: true
                                    font.pixelSize: sheet.theme.small
                                    color: sheet.theme.muted
                                }
                                Button {
                                    objectName: "wdPlaceGo"
                                    visible: place.modelData.here === true
                                    flat: true
                                    leftPadding: 0
                                    text: qsTr("Go to This Place")
                                    onClicked: {
                                        sheet.app.showWordPlace(sheet.wordId, place.modelData.index)
                                        sheet.close()
                                        sheet.placeOpened()
                                    }
                                }
                                Label {
                                    objectName: "wdPlaceMissing"
                                    visible: place.modelData.here !== true
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: qsTr("This book isn't on this phone.")
                                    font.pixelSize: sheet.theme.px(12)
                                    color: sheet.theme.muted
                                }
                            }
                        }
                    }
                }
                // The sentence saved with the word when it is no place's (a typed translation, for one).
                Label {
                    visible: (sheet.d.ownSentence || "") !== ""
                    Layout.topMargin: 8
                    text: qsTr("Saved Sentence")
                    font.pixelSize: sheet.theme.body
                    font.weight: Font.DemiBold
                    color: sheet.theme.fg
                }
                Rectangle {
                    objectName: "wdOwnSentence"
                    visible: (sheet.d.ownSentence || "") !== ""
                    Layout.fillWidth: true
                    implicitHeight: own.implicitHeight + 20
                    radius: 12
                    color: sheet.theme.surface
                    border.color: sheet.theme.line
                    ColumnLayout {
                        id: own
                        x: 14
                        y: 10
                        width: parent.width - 28
                        spacing: 4
                        Label {
                            objectName: "wdOwnSentenceText"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            textFormat: Text.StyledText
                            text: sheet.d.ownSentence || ""
                            font.family: sheet.theme.serif
                            font.pixelSize: sheet.theme.px(17)
                            color: sheet.theme.fg
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            visible: (sheet.d.ownMeaning || "") !== ""
                            text: qsTr("Meaning here: %1").arg(sheet.d.ownMeaning || "")
                            font.pixelSize: sheet.theme.small
                            color: sheet.theme.fg
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            visible: (sheet.d.ownTranslation || "") !== ""
                            text: sheet.d.ownTranslation || ""
                            font.italic: true
                            font.pixelSize: sheet.theme.small
                            color: sheet.theme.muted
                        }
                    }
                }

                // Practice: how often it was looked up, when it came, the decks it is in.
                SectionTitle { text: qsTr("PRACTICE") }
                Text14 {
                    objectName: "wdPractice"
                    text: {
                        const lines = []
                        const n = sheet.d.lookups || 0
                        lines.push(n === 1 ? qsTr("Looked up once") : qsTr("Looked up %1 times").arg(n))
                        if (sheet.d.added) lines.push(qsTr("Added %1").arg(sheet.d.added))
                        if (sheet.d.lastSeen) lines.push(qsTr("Last seen %1").arg(sheet.d.lastSeen))
                        const decks = sheet.d.decks || []
                        lines.push(decks.length === 0 ? qsTr("In no deck")
                                   : qsTr("In %1: %2").arg(decks.length === 1 ? qsTr("1 deck") : qsTr("%1 decks").arg(decks.length)).arg(decks.join(", ")))
                        return lines.join("\n")
                    }
                }
            }
        }
        // The word's actions.
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: sheet.theme.line }
        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.topMargin: 4
            Layout.bottomMargin: 4 + (sheet.app ? sheet.app.safeBottom : 0)
            spacing: 2
            Button {
                objectName: "wdStar"
                flat: true
                text: sheet.d.starred === true ? qsTr("Unstar") : qsTr("Star")
                onClicked: sheet.app.setWordStarred(sheet.wordId, sheet.d.starred !== true)
            }
            Button {
                objectName: "wdChangeMeaning"
                flat: true
                text: qsTr("Change Meaning…")
                onClicked: sheet.changeMeaningRequested(sheet.wordId, sheet.d.lemma || sheet.d.text || "", sheet.d.meaning || "")
            }
            Button {
                objectName: "wdStartOver"
                flat: true
                text: qsTr("Start Over")
                onClicked: {
                    sheet.app.startOverWord(sheet.wordId)
                    startedOver.visible = true
                }
            }
            Button {
                objectName: "wdDelete"
                flat: true
                text: qsTr("Delete")
                onClicked: {
                    const id = sheet.wordId
                    sheet.close()
                    sheet.app.removeWord(id)
                }
            }
            Label {
                id: startedOver
                objectName: "wdStatus"
                visible: false
                text: qsTr("The word's cards are new again.")
                font.pixelSize: sheet.theme.small
                color: sheet.theme.muted
                topPadding: 14
            }
        }
    }
    onClosed: startedOver.visible = false
}
