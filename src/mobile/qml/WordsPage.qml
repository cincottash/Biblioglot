// Words: Practice (flashcards with spaced repetition, the same cards and schedule as the desktop) and the Word List
// (every word looked up or highlighted, with its meaning and the sentence it was in; star or delete one).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Page {
    id: words
    property MobileApp app
    property Theme theme
    property int tab: 0   // 0 Practice, 1 Word List, 2 Translate
    // Under the book while reading (the owner's request, 2026-11-29: as the desktop's practice workspace beside the
    // page): a smaller header, and Close instead of Back.
    property bool docked: false
    signal closeRequested()
    readonly property var p: app ? app.practice : ({})
    // A flashcard showing (not the practice menu): the book beside it doesn't turn its pages (ReaderPage.cardsUp).
    readonly property bool cardsShowing: tab === 0 && p.active === true && p.atMenu !== true

    function startPractice() { tab = 0; app.startPractice() }
    // Android's Back inside this screen first (Main.goBack): from a card to the practice menu, the session kept (the
    // owner's request, 2026-12-09); from there the screen closes, and the session waits for the next time. Words
    // selected in the Word List: unselected first.
    function backInside() {
        if (words.tab === 1 && words.chosen.length > 0) { words.chosen = []; return true }
        if (words.tab === 0 && words.p.active === true && words.p.atMenu !== true) { app.showPracticeMenu(); return true }
        return false
    }
    // The words selected in the Word List (the owner's request, 2026-12-10, as on the desktop): practised on their own
    // now, or added to a deck.
    property var chosen: []
    function toggleChosen(id) {
        const at = chosen.indexOf(id)
        const next = chosen.slice()
        if (at >= 0) next.splice(at, 1)
        else next.push(id)
        chosen = next
    }
    function practiceChosen() {
        const ids = chosen
        chosen = []
        tab = 0
        app.practiceWords(ids)
    }
    // The deck words were just added to: practised from the Word List at once (the owner's request, 2026-12-10, as on
    // the desktop: "after I make a deck from this menu, I want to be able to start practicing it from this same menu").
    property int addedDeck: 0
    property string addedText: ""
    function addChosenToDeck(deckId) {
        app.addToDeck(deckId, chosen)
        chosen = []
        const d = app.decks().find(function(x) { return x.id === deckId })
        addedDeck = d ? deckId : 0
        addedText = d ? qsTr("Added to %1 (%2)").arg(d.name).arg(d.words) : ""
    }
    function practiceAddedDeck() {
        const id = addedDeck
        addedDeck = 0
        app.setOption("practiceBook", -1000 - id)
        tab = 0
        app.startPractice()
    }
    onChosenChanged: if (chosen.length > 0) addedDeck = 0

    // ---- The card's animations (Practice > Animations, as on the desktop): a picture of the card before, the change
    // made under it, a picture after, then drawn turning from one to the other (CardTurn: the page turns' styles).
    function animateCard(style, ms, direction, change) {
        turnAnim.stop()
        turnLayer.visible = false
        if (style === "none" || !cardArea.visible || cardArea.width < 1) { change(); return }
        face.grabToImage(function(before) {
            turnLayer.from = before.image
            turnLayer.to = before.image
            turnLayer.style = style
            turnLayer.direction = direction
            turnLayer.motion = words.app.options.cardMotion || "smooth"
            turnLayer.progress = 0
            turnLayer.visible = true   // the card as it was, while it changes under it
            change()
            if (words.p.active !== true) { turnLayer.visible = false; return }   // past the last card
            face.grabToImage(function(after) {
                turnLayer.to = after.image
                turnAnim.duration = ms
                turnAnim.start()
            })
        })
    }
    // Turned over (a tap, or the answer typed), and back.
    function flipCard() {
        const back = words.p.revealed === true
        animateCard(words.app.options.cardFlip || "none", words.app.options.cardFlipMs || 400, back ? -1 : 1, function() { words.app.turnCard() })
    }
    // Type the Answer: checked, the card turning over to the answer.
    function checkAnswer() {
        const typed = answer.text
        answer.text = ""
        animateCard(words.app.options.cardFlip || "none", words.app.options.cardFlipMs || 400, 1, function() { words.app.checkTyped(typed) })
    }
    // Previous Card and Next Card: the chosen animation (a swipe keeps the card following the finger).
    function goCard(forward) {
        if (!forward && words.p.first === true) {   // nothing before the first card
            words.app.swipeCard(false)
            return
        }
        animateCard(words.app.options.cardNext || "none", words.app.options.cardNextMs || 300, forward ? 1 : -1, function() { words.app.swipeCard(forward) })
    }

    component Section: Label {
        Layout.topMargin: 14
        font.pixelSize: 12
        font.weight: Font.DemiBold
        font.letterSpacing: 1
        color: words.theme.muted
    }
    // A box's words and, under them, what the box does (the owner's report, 2026-12-13: "I don't really understand
    // what the checkboxes mean ... make it more obvious or include an explanation"; as on the desktop).
    component BoxWords: Column {
        id: boxWords
        property Item box
        property string hint: ""
        leftPadding: box ? box.indicator.width + box.spacing : 0
        spacing: 2
        Label {
            width: boxWords.width - boxWords.leftPadding
            text: boxWords.box ? boxWords.box.text : ""
            wrapMode: Text.Wrap
            color: words.theme.fg
        }
        Label {
            objectName: boxWords.box ? boxWords.box.objectName + "Hint" : ""
            width: boxWords.width - boxWords.leftPadding
            visible: boxWords.hint !== ""
            text: boxWords.hint
            wrapMode: Text.Wrap
            color: words.theme.muted
            font.pixelSize: 12
        }
    }
    // A practice option: a check box bound to one of the app's options by name.
    component Option: CheckBox {
        id: opt
        property string key
        property string hint: ""
        Layout.fillWidth: true
        checked: words.app.options[key] === true
        onToggled: words.app.setOption(key, checked)
        contentItem: BoxWords { box: opt; hint: opt.hint }
    }

    background: Rectangle { color: words.theme.bg }

    // A word's actions (a tap on it in the Word List).
    Menu {
        id: wordMenu
        objectName: "wordMenu"
        property int wordId: 0
        property string meaning: ""
        property string headword: ""
        property int lookups: 0
        // Everything about the word on one page (the owner's request, 2026-12-11, as the desktop's Word Details…): its
        // meanings and every place it was read in (Places… before), Star, Start Over and Delete.
        MenuItem {
            objectName: "wordDetailsItem"
            text: qsTr("Word Details")
            font.weight: Font.DemiBold
            onTriggered: wordDetails.openFor(wordMenu.wordId)
        }
        // Read aloud (the owner's request, 2026-12-15: "add text to speech in the word list menu").
        MenuItem {
            objectName: "wordHear"
            text: qsTr("Hear Pronunciation")
            onTriggered: words.app.hearWord(wordMenu.wordId)
        }
        MenuItem {
            objectName: "wordShowInBook"
            text: qsTr("Show in Book")
            // Back to the reader (its book, or the word's book once it opens).
            onTriggered: { words.app.showWordInBook(wordMenu.wordId); words.closeRequested() }
        }
        MenuItem {
            objectName: "wordChangeMeaning"
            text: qsTr("Change Meaning…")
            onTriggered: meaningDialog.openFor(wordMenu.wordId, wordMenu.headword, wordMenu.meaning)
        }
        // Select words to practice them on their own or keep them in a deck (also: press and hold a word).
        MenuItem {
            objectName: "wordSelect"
            text: qsTr("Select (for Practice or a Deck)")
            onTriggered: words.chosen = [wordMenu.wordId]
        }
    }
    // Change Meaning (the owner's request, 2026-12-08, as on the desktop): type a meaning, or tap one of the word's own
    // meanings or of what each translation engine gives (asked as the dialog opens; their answers fill in as they come).
    Dialog {
        id: meaningDialog
        objectName: "meaningDialog"
        anchors.centerIn: parent
        width: parent.width - 32
        height: Math.min(parent.height - 48, implicitHeight)
        modal: true
        property int wordId: 0
        property string headword: ""
        property string source: ""   // where the meaning in the box came from: "saved", an engine; "" typed
        title: headword !== "" ? qsTr("Change Meaning: %1").arg(headword) : qsTr("Change Meaning")
        standardButtons: Dialog.Cancel | Dialog.Save
        function openFor(id, word, meaning) {
            wordId = id
            headword = word
            source = ""
            meaningField.text = meaning
            words.app.askMeanings(id)
            open()
        }
        function updateSave() {
            const save = standardButton(Dialog.Save)
            if (save) save.enabled = meaningField.text.trim() !== ""
        }
        onOpened: updateSave()
        contentItem: ColumnLayout {
            spacing: 8
            TextField {
                id: meaningField
                objectName: "meaningField"
                Layout.fillWidth: true
                placeholderText: qsTr("Type a Meaning, or Choose One Below")
                onTextChanged: meaningDialog.updateSave()
                onTextEdited: meaningDialog.source = ""
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Meanings From Your Word List and the Translation Engines")
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: words.theme.muted
            }
            ListView {
                id: choiceList
                objectName: "meaningChoices"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: Math.min(contentHeight, words.height * 0.5)
                clip: true
                model: meaningDialog.opened ? words.app.meaningChoices : []
                delegate: ColumnLayout {
                    id: group
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    spacing: 0
                    // The list's name: a tap folds or unfolds it (the owner's request, 2026-12-10); folded, it says
                    // how many meanings it holds.
                    ItemDelegate {
                        objectName: "meaningGroup" + group.index
                        Layout.fillWidth: true
                        topPadding: group.index > 0 ? 12 : 4
                        bottomPadding: 4
                        leftPadding: 0
                        contentItem: Label {
                            readonly property string name: group.modelData.asking ? qsTr("%1 · Asking…").arg(group.modelData.label) : group.modelData.label
                            text: (group.modelData.folded ? "▸ " : "▾ ")
                                  + (group.modelData.folded && group.modelData.meanings.length > 0
                                     ? qsTr("%1 (%2)").arg(name).arg(group.modelData.meanings.length) : name)
                            font.weight: Font.DemiBold
                            color: words.theme.fg
                            elide: Text.ElideRight
                        }
                        onClicked: words.app.toggleMeaningGroup(group.modelData.source)
                    }
                    Repeater {
                        model: group.modelData.folded ? [] : group.modelData.meanings
                        delegate: ItemDelegate {
                            id: choice
                            required property string modelData
                            objectName: "meaningChoice"
                            Layout.fillWidth: true
                            implicitHeight: 44
                            leftPadding: 12
                            highlighted: meaningField.text === choice.modelData && meaningDialog.source === group.modelData.source
                            contentItem: Label {
                                text: choice.modelData
                                font.family: words.theme.serif
                                font.pixelSize: words.theme.body
                                font.weight: group.modelData.source === "saved" && choice.modelData === group.modelData.shown ? Font.DemiBold : Font.Normal
                                color: words.theme.fg
                                elide: Text.ElideRight
                                verticalAlignment: Text.AlignVCenter
                            }
                            onClicked: {
                                meaningField.text = choice.modelData
                                meaningDialog.source = group.modelData.source
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        leftPadding: 12
                        visible: !group.modelData.folded && (group.modelData.asking || (group.modelData.meanings.length === 0 && group.modelData.why !== ""))
                        text: group.modelData.asking ? qsTr("Asking…") : group.modelData.why
                        wrapMode: Text.Wrap
                        font.italic: true
                        font.pixelSize: 13
                        color: words.theme.muted
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Engines that are off or not set up aren't asked (Settings).")
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: words.theme.muted
            }
        }
        onAccepted: {
            if (meaningField.text.trim() === "") return
            if (source !== "") words.app.chooseMeaningFrom(wordId, meaningField.text, source)
            else words.app.setWordMeaning(wordId, meaningField.text)
        }
    }
    // Word Details (the owner's request, 2026-12-11, as on the desktop): everything about one word on one page, every
    // place with its whole sentence included (the places' own sheet before).
    WordDetailsSheet {
        id: wordDetails
        app: words.app
        theme: words.theme
        onChangeMeaningRequested: (id, headword, meaning) => meaningDialog.openFor(id, headword, meaning)
        onPlaceOpened: words.closeRequested()
    }
    // Redefine in Context: what is left, asked before a run.
    Dialog {
        id: contextAsk
        objectName: "contextAsk"
        anchors.centerIn: parent
        width: parent.width - 32
        modal: true
        title: qsTr("Redefine in Context")
        readonly property var c: words.app ? words.app.contextPass : ({})
        standardButtons: (c.left || 0) > 0 ? Dialog.Cancel | Dialog.Ok : Dialog.Close
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                objectName: "contextAskText"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: words.theme.fg
                text: (contextAsk.c.left || 0) <= 0
                      ? qsTr("Every word is defined in context already.")
                      : qsTr("%1, %2: each sentence goes to Gemini Flash, which says what the word means in it. A meaning a word doesn't have yet is added to its meanings. A copy of the library is kept first.")
                            .arg(contextAsk.c.left === 1 ? qsTr("1 word") : qsTr("%1 words").arg(contextAsk.c.left))
                            .arg(contextAsk.c.sentences === 1 ? qsTr("1 sentence") : qsTr("%1 sentences").arg(contextAsk.c.sentences || 0))
            }
            // The meanings a word had before its sentences were asked that none of them uses (the owner's choice,
            // 2026-12-10): what would go is shown first, then asked.
            Button {
                objectName: "contextUnused"
                flat: true
                text: qsTr("Remove Unused Meanings…")
                onClicked: {
                    unusedAsk.found = words.app.unusedMeanings()
                    contextAsk.close()
                    unusedAsk.open()
                }
            }
            Button {
                objectName: "contextUndo"
                flat: true
                visible: contextAsk.c.canUndo === true
                text: qsTr("Undo Last Run")
                onClicked: {
                    words.app.undoContextRun()   // its result in the Word List's line under the buttons
                    contextAsk.close()
                }
            }
        }
        onAccepted: words.app.startContextPass()
    }
    // Remove Unused Meanings: how many and a few of them, asked before anything goes.
    Dialog {
        id: unusedAsk
        objectName: "unusedAsk"
        anchors.centerIn: parent
        width: parent.width - 32
        modal: true
        title: qsTr("Remove Unused Meanings")
        property var found: ({})
        standardButtons: (found.words || 0) > 0 ? Dialog.Cancel | Dialog.Ok : Dialog.Close
        contentItem: Label {
            objectName: "unusedAskText"
            wrapMode: Text.Wrap
            color: words.theme.fg
            text: (unusedAsk.found.words || 0) <= 0
                  ? qsTr("No word has a meaning its sentences don't use. Only words whose sentences were all asked are looked at.")
                  : qsTr("Take away %1 from %2? The meaning shown stays. A copy of the library is kept first; Undo Last Run puts them back.\n\n%3")
                        .arg(unusedAsk.found.meanings === 1 ? qsTr("1 meaning") : qsTr("%1 meanings").arg(unusedAsk.found.meanings))
                        .arg(unusedAsk.found.words === 1 ? qsTr("1 word") : qsTr("%1 words").arg(unusedAsk.found.words))
                        .arg(unusedAsk.found.examples || "")
        }
        onAccepted: words.app.removeUnusedMeanings()   // its result in the Word List's line under the buttons
    }
    // Add to Deck: the decks, with how many words each has, and New Deck… (named, then the words go in).
    Dialog {
        id: deckPicker
        objectName: "deckPicker"
        anchors.centerIn: parent
        width: parent.width - 32
        modal: true
        title: qsTr("Add %1 to Deck").arg(words.chosen.length === 1 ? qsTr("1 Word") : qsTr("%1 Words").arg(words.chosen.length))
        standardButtons: Dialog.Cancel
        property var decks: []
        onAboutToShow: decks = words.app.decks()
        contentItem: ListView {
            clip: true
            implicitHeight: Math.min(contentHeight, words.height - 240)
            model: deckPicker.decks
            delegate: ItemDelegate {
                id: deckRow
                required property var modelData
                required property int index
                objectName: "deckChoice" + index
                width: ListView.view.width
                text: qsTr("%1 (%2)").arg(deckRow.modelData.name).arg(deckRow.modelData.words)
                onClicked: {
                    words.addChosenToDeck(deckRow.modelData.id)
                    deckPicker.close()
                }
            }
            footer: ItemDelegate {
                objectName: "deckNew"
                width: ListView.view ? ListView.view.width : 0
                text: qsTr("New Deck…")
                onClicked: { deckPicker.close(); deckName.ask("new", 0, "") }
            }
        }
    }
    // A deck's name: a new one (the selected words go in), the words chosen for practice kept as one, or another name.
    Dialog {
        id: deckName
        objectName: "deckName"
        anchors.centerIn: parent
        width: parent.width - 32
        modal: true
        property string mode: "new"   // "new", "save", "rename"
        property int deckId: 0
        title: mode === "rename" ? qsTr("Rename Deck") : mode === "save" ? qsTr("Save as Deck") : qsTr("New Deck")
        // OK keeps the dialog open until the name is free (an action, not an accept).
        footer: DialogButtonBox {
            Button {
                objectName: "deckNameCancel"
                text: qsTr("Cancel")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                objectName: "deckNameOk"
                text: qsTr("OK")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: deckName.done()
            }
        }
        function ask(how, id, current) {
            mode = how
            deckId = id
            nameField.text = current !== "" ? current : qsTr("Deck %1").arg(words.app.decks().length + 1)
            taken.visible = false
            open()
        }
        // The name chosen, or (taken) the dialog stays open and says so.
        function done() {
            const name = nameField.text.trim()
            if (name === "") return
            let ok = false
            if (mode === "rename") ok = words.app.renameDeck(deckId, name)
            else if (mode === "save") ok = words.app.saveChosenAsDeck(name) > 0
            else {
                const id = words.app.createDeck(name)
                if (id > 0) { words.addChosenToDeck(id); ok = true }
            }
            if (ok) close()
            else taken.visible = true
        }
        closePolicy: Popup.CloseOnEscape
        contentItem: ColumnLayout {
            spacing: 8
            TextField {
                id: nameField
                objectName: "deckNameField"
                Layout.fillWidth: true
                placeholderText: qsTr("Name")
                onAccepted: deckName.done()
            }
            Label {
                id: taken
                objectName: "deckNameTaken"
                Layout.fillWidth: true
                visible: false
                text: qsTr("There is already a deck with this name.")
                wrapMode: Text.Wrap
                font.pixelSize: 13
                color: words.theme.muted
            }
        }
    }
    Dialog {
        id: deckDelete
        objectName: "deckDeleteDialog"
        anchors.centerIn: parent
        width: parent.width - 32
        modal: true
        title: qsTr("Delete Deck")
        standardButtons: Dialog.Cancel | Dialog.Ok
        readonly property int deckId: (words.app.options.wordBook || 0) <= -1000 ? -1000 - words.app.options.wordBook : 0
        contentItem: Label {
            text: qsTr("Delete this deck? Its words stay in the Word List.")
            wrapMode: Text.Wrap
            color: words.theme.fg
        }
        onAccepted: words.app.deleteDeck(deckId)
    }
    Component.onCompleted: app.refreshPractice()
    StackView.onRemoved: app.endPractice()

    header: Rectangle {
        height: words.docked ? 52 : 106
        color: words.theme.surface
        IconButton {
            objectName: "closeDockedWords"
            visible: words.docked
            anchors.right: parent.right
            anchors.rightMargin: 2
            anchors.verticalCenter: parent.verticalCenter
            theme: words.theme
            iconName: "close"
            text: qsTr("Close")
            onClicked: words.closeRequested()
        }
        // To the book's other side (the owner's request, 2026-12-07, as on the desktop): left or right on a wide
        // screen, above or below the book upright.
        IconButton {
            objectName: "moveDockedWords"
            visible: words.docked
            anchors.right: parent.right
            anchors.rightMargin: 48
            anchors.verticalCenter: parent.verticalCenter
            theme: words.theme
            iconName: "swap"
            text: qsTr("Move to the Other Side")
            onClicked: words.app.setOption("practiceOnLeft", !(words.app.options.practiceOnLeft === true))
        }
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 56
                visible: !words.docked
                IconButton { theme: words.theme; iconName: "back"; text: qsTr("Back"); onClicked: words.closeRequested() }
                Label { text: qsTr("Words"); font.pixelSize: words.theme.title; font.weight: Font.DemiBold; color: words.theme.fg; Layout.fillWidth: true }
            }
            // The sections in one segmented control with icons, its pill sliding to the one chosen (as on the
            // desktop: the owner's request, 2026-11-28).
            Rectangle {
                id: sections
                objectName: "sections"
                Layout.fillWidth: true
                Layout.preferredHeight: 44
                Layout.leftMargin: 12
                Layout.rightMargin: words.docked ? 96 : 12   // docked: room for Move and Close
                Layout.topMargin: words.docked ? 4 : 0
                Layout.bottomMargin: 6
                radius: 14
                color: words.theme.pop
                border.color: words.theme.line
                readonly property real segment: (width - 8) / 3
                Rectangle {
                    objectName: "sectionPill"
                    x: 4 + words.tab * sections.segment
                    y: 4
                    width: sections.segment
                    height: sections.height - 8
                    radius: 10
                    color: words.theme.accent
                    Behavior on x { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                }
                Row {
                    x: 4
                    y: 4
                    Repeater {
                        model: [{ icon: "cards", text: qsTr("Practice"), id: "tabPractice" },
                                { icon: "list", text: qsTr("Word List"), id: "tabWordList" },
                                { icon: "translate", text: qsTr("Translate"), id: "tabTranslate" }]
                        delegate: AbstractButton {
                            required property var modelData
                            required property int index
                            objectName: modelData.id
                            width: sections.segment
                            height: sections.height - 8
                            background: Item {}
                            // Inside its own part, whatever the width (the owner's screenshot, 2026-12-16: under the
                            // book on a phone the three ran into each other): the icon only when there is room for it
                            // too, the words smaller when they still don't fit.
                            contentItem: Item {
                                id: tabFace
                                readonly property real room: sections.segment - 10
                                readonly property bool withIcon: room >= 18 + 6 + tabText.implicitWidth
                                Row {
                                    anchors.centerIn: parent
                                    spacing: 6
                                    Icon {
                                        anchors.verticalCenter: parent.verticalCenter
                                        visible: tabFace.withIcon
                                        width: 18
                                        height: 18
                                        name: modelData.icon
                                        color: words.tab === index ? words.theme.accentText : words.theme.muted
                                    }
                                    Label {
                                        id: tabText
                                        objectName: modelData.id + "Text"
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: Math.min(implicitWidth, tabFace.room - (tabFace.withIcon ? 24 : 0))
                                        text: modelData.text
                                        font.pixelSize: words.theme.small + 1
                                        font.weight: Font.DemiBold
                                        fontSizeMode: Text.HorizontalFit
                                        minimumPixelSize: 9
                                        elide: Text.ElideRight
                                        horizontalAlignment: Text.AlignHCenter
                                        color: words.tab === index ? words.theme.accentText : words.theme.muted
                                    }
                                }
                            }
                            onClicked: words.tab = index
                        }
                    }
                }
            }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: words.theme.line }
    }

    StackLayout {
        anchors.fill: parent
        currentIndex: words.tab

        // ---- Practice
        Item {
            // The start: how many cards, Start, and the desktop's practice options below it.
            Flickable {
                visible: words.p.active !== true || words.p.atMenu === true
                anchors.fill: parent
                contentHeight: start.implicitHeight + 48
                clip: true
            ColumnLayout {
                id: start
                x: 24
                y: 24
                width: parent.width - 48
                spacing: 14
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: (words.p.summary || "").length > 0 ? words.p.summary
                          : (words.p.cards === 1 ? qsTr("1 Card to Practice") : qsTr("%1 Cards to Practice").arg(words.p.cards || 0))
                    font.pixelSize: words.theme.body
                    color: words.theme.fg
                }
                // The order the cards come in.
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 10
                    Label { text: qsTr("Order"); color: words.theme.fg }
                    ComboBox {
                        id: order
                        objectName: "practiceOrder"
                        textRole: "label"
                        valueRole: "key"
                        model: [
                            {"key": "random", "label": qsTr("Random")},
                            {"key": "alphabetical", "label": qsTr("Alphabetical")},
                            {"key": "newest", "label": qsTr("Newest First")},
                            {"key": "oldest", "label": qsTr("Oldest First")},
                            {"key": "book", "label": qsTr("Book Order")}
                        ]
                        Component.onCompleted: currentIndex = Math.max(0, indexOfValue(words.app.practiceOrder))
                        onActivated: words.app.practiceOrder = currentValue
                    }
                }
                // Continue Practice: the session left with Practice Menu (or Back), at the same card.
                Button {
                    objectName: "continuePractice"
                    Layout.alignment: Qt.AlignHCenter
                    visible: words.p.atMenu === true
                    text: qsTr("Continue Practice")
                    highlighted: true
                    onClicked: words.app.continuePractice()
                }
                Button {
                    objectName: "startPractice"
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Start Practice")
                    highlighted: words.p.atMenu !== true
                    enabled: (words.p.cards || 0) > 0 && words.p.tooFew !== true
                    onClicked: words.app.startPractice()
                }
                // A deck of one word isn't practised (the owner's rule, 2026-12-15).
                Label {
                    objectName: "practiceTooFew"
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    visible: words.p.tooFew === true
                    text: qsTr("A deck needs two or more words to practice.")
                    font.pixelSize: words.theme.small
                    color: words.theme.muted
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    visible: (words.p.words || 0) === 0
                    text: qsTr("Words highlighted while reading become flashcards here.")
                    font.pixelSize: words.theme.small
                    color: words.theme.muted
                }

                // ---- The options (the same as the desktop's Practice page).
                Section { text: qsTr("WHAT TO PRACTICE") }
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("Words From"); color: words.theme.fg }
                    ComboBox {
                        id: fromBook
                        objectName: "practiceBook"
                        Layout.fillWidth: true
                        textRole: "title"
                        valueRole: "id"
                        // The books, then the words chosen and the decks (made again when the words or decks change).
                        model: { const n = words.app ? words.app.wordCount : 0; return [{"id": 0, "title": qsTr("All Books")}].concat(words.app ? words.app.wordBooks() : []) }
                        Component.onCompleted: currentIndex = Math.max(0, indexOfValue(words.app.options.practiceBook))
                        onModelChanged: currentIndex = Math.max(0, indexOfValue(words.app.options.practiceBook))
                        onActivated: words.app.setOption("practiceBook", currentValue)
                        Connections {
                            target: words.app
                            function onOptionsChanged() { fromBook.currentIndex = Math.max(0, fromBook.indexOfValue(words.app.options.practiceBook)) }
                        }
                    }
                }
                // The words chosen in the Word List: kept as a deck (the owner's request, 2026-12-10, as on the desktop).
                Label {
                    objectName: "practiceSaveChosen"
                    Layout.alignment: Qt.AlignRight
                    visible: (words.app.options.practiceBook || 0) === -2
                    text: qsTr("Save as Deck…")
                    color: words.theme.accent
                    font.underline: true
                    MouseArea { anchors.fill: parent; anchors.margins: -8; onClicked: deckName.ask("save", 0, "") }
                }
                Section { text: qsTr("CARDS") }
                Label {
                    objectName: "practiceCardsIntro"
                    Layout.fillWidth: true
                    text: qsTr("Each kind ticked gives every word one more card.")
                    wrapMode: Text.Wrap
                    color: words.theme.muted
                    font.pixelSize: 12
                }
                Repeater {
                    // The kinds of card; at least one stays on. Sentence With a Gap isn't offered any more (the owner's
                    // request, 2026-12-10, as on the desktop); a choice saved before goes at the next change here.
                    // Under each, what the card shows and asks.
                    model: [{"key": "recognize", "label": qsTr("Book Language → %1").arg(words.app.alongsideText.title || ""),
                             "hint": qsTr("The card shows the word as the book has it; you say what it means in %1.").arg(words.app.alongsideText.title || "")},
                            {"key": "recall", "label": qsTr("%1 → Book Language").arg(words.app.alongsideText.title || ""),
                             "hint": qsTr("The card shows the meaning in %1; you say the word in the book's language.").arg(words.app.alongsideText.title || "")},
                            {"key": "definition", "label": qsTr("Definition → Word"),
                             "hint": qsTr("The card shows the word's definition in the book's language; you say the word.")}]
                    delegate: CheckBox {
                        id: dir
                        required property var modelData
                        objectName: "dir-" + modelData.key
                        Layout.fillWidth: true
                        text: modelData.label
                        checked: (words.app.options.practiceDirections || []).indexOf(modelData.key) >= 0
                        onToggled: {
                            let d = (words.app.options.practiceDirections || []).filter(k => k !== modelData.key && k !== "cloze")
                            if (checked) d.push(modelData.key)
                            words.app.setOption("practiceDirections", d)
                        }
                        contentItem: BoxWords { box: dir; hint: dir.modelData.hint }
                    }
                }
                Section { text: qsTr("WHICH WORDS") }
                Option {
                    objectName: "practicePassages"
                    key: "practicePassages"
                    text: qsTr("Include Passages (Longer Selections)")
                    hint: qsTr("Also the phrases and sentences you saved, not only single words.")
                }
                Option {
                    objectName: "practiceStarred"
                    key: "practiceStarredOnly"
                    text: qsTr("Starred Words Only")
                    hint: qsTr("Only the words you marked with a star in the Word List.")
                }
                // How: two short choices (the owner's request, 2026-12-10: "this menu is really confusing"; what joins the
                // Word List is in Settings now).
                Section { text: qsTr("HOW") }
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 10
                    Label { text: qsTr("Answer"); color: words.theme.fg }
                    ComboBox {
                        objectName: "practiceAnswer"
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "key"
                        model: [{"key": false, "label": qsTr("Turn the Card")}, {"key": true, "label": qsTr("Type It")}]
                        currentIndex: words.app.options.practiceTyped === true ? 1 : 0
                        onActivated: words.app.setOption("practiceTyped", currentValue)
                    }
                    Label { text: qsTr("Card Front"); color: words.theme.fg }
                    ComboBox {
                        objectName: "practiceFront"
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "key"
                        model: [{"key": false, "label": qsTr("The Word Alone")}, {"key": true, "label": qsTr("The Word in Its Sentence")}]
                        currentIndex: words.app.options.practiceSentenceFront === true ? 1 : 0
                        onActivated: words.app.setOption("practiceSentenceFront", currentValue)
                    }
                }
                // The card turning over and the next card coming, as the page turns are set (as on the desktop).
                Section { text: qsTr("ANIMATIONS") }
                Label { text: qsTr("Turning a Card"); color: words.theme.fg }
                ComboBox {
                    objectName: "cardFlipStyle"
                    Layout.fillWidth: true
                    textRole: "name"
                    valueRole: "key"
                    model: words.app ? words.app.pageTurnStyles() : []
                    currentIndex: Math.max(0, indexOfValue(words.app.options.cardFlip || "card"))
                    onActivated: words.app.setOption("cardFlip", currentValue)
                }
                Label {
                    visible: (words.app.options.cardFlip || "card") !== "none"
                    text: qsTr("Duration: %1 s").arg(Number((flipMs.pressed ? flipMs.value : (words.app.options.cardFlipMs || 400)) / 1000).toLocaleString(Qt.locale(), 'f', 2))
                    color: words.theme.muted
                    font.pixelSize: words.theme.small
                }
                Slider {
                    id: flipMs
                    objectName: "cardFlipMs"
                    Layout.fillWidth: true
                    visible: (words.app.options.cardFlip || "card") !== "none"
                    from: 100; to: 1000; stepSize: 50; snapMode: Slider.SnapAlways
                    value: words.app.options.cardFlipMs || 400
                    onPressedChanged: if (!pressed) words.app.setOption("cardFlipMs", value)
                }
                Label { text: qsTr("Next Card"); color: words.theme.fg }
                ComboBox {
                    objectName: "cardNextStyle"
                    Layout.fillWidth: true
                    textRole: "name"
                    valueRole: "key"
                    model: words.app ? words.app.pageTurnStyles() : []
                    currentIndex: Math.max(0, indexOfValue(words.app.options.cardNext || "slide"))
                    onActivated: words.app.setOption("cardNext", currentValue)
                }
                Label {
                    visible: (words.app.options.cardNext || "slide") !== "none"
                    text: qsTr("Duration: %1 s").arg(Number((nextMs.pressed ? nextMs.value : (words.app.options.cardNextMs || 300)) / 1000).toLocaleString(Qt.locale(), 'f', 2))
                    color: words.theme.muted
                    font.pixelSize: words.theme.small
                }
                Slider {
                    id: nextMs
                    objectName: "cardNextMs"
                    Layout.fillWidth: true
                    visible: (words.app.options.cardNext || "slide") !== "none"
                    from: 100; to: 1000; stepSize: 50; snapMode: Slider.SnapAlways
                    value: words.app.options.cardNextMs || 300
                    onPressedChanged: if (!pressed) words.app.setOption("cardNextMs", value)
                }
                Label {
                    visible: (words.app.options.cardFlip || "card") !== "none" || (words.app.options.cardNext || "slide") !== "none"
                    text: qsTr("Motion")
                    color: words.theme.fg
                }
                ComboBox {
                    objectName: "cardMotion"
                    Layout.fillWidth: true
                    visible: (words.app.options.cardFlip || "card") !== "none" || (words.app.options.cardNext || "slide") !== "none"
                    textRole: "name"
                    valueRole: "key"
                    model: words.app ? words.app.pageTurnMotions() : []
                    currentIndex: Math.max(0, indexOfValue(words.app.options.cardMotion || "smooth"))
                    onActivated: words.app.setOption("cardMotion", currentValue)
                }
                // The cards' text (the owner's request, 2026-12-15, as on the desktop): a font and a size.
                Section { text: qsTr("CARD TEXT") }
                Label { text: qsTr("Font"); color: words.theme.fg }
                ComboBox {
                    objectName: "cardFont"
                    Layout.fillWidth: true
                    textRole: "name"
                    valueRole: "key"
                    // The phone's fonts, Literata (the card's usual one) first.
                    model: words.app ? [{"key": "", "name": qsTr("Literata (Usual)")}].concat(words.app.fonts().slice(1).filter(f => f.key !== "Literata")) : []
                    currentIndex: Math.max(0, indexOfValue(words.app.options.cardFont || ""))
                    onActivated: words.app.setOption("cardFont", currentValue)
                }
                Label {
                    text: qsTr("Text Size: %1 %").arg(Math.round(cardTextSize.value))
                    color: words.theme.fg
                }
                Slider {
                    id: cardTextSize
                    objectName: "cardTextSize"
                    Layout.fillWidth: true
                    from: 60; to: 200; stepSize: 10; snapMode: Slider.SnapAlways
                    value: words.app.options.cardTextPct || 100
                    onPressedChanged: if (!pressed) words.app.setOption("cardTextPct", value)
                }
            }
            }

            // A card. The card's own row reaches the screen's sides: the strips beside the card take taps (cardArea).
            ColumnLayout {
                visible: words.p.active === true && words.p.atMenu !== true
                anchors.fill: parent
                anchors.topMargin: 20
                anchors.bottomMargin: 20
                spacing: 10
                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 20
                    Layout.rightMargin: 20
                    Label { text: words.p.direction || ""; color: words.theme.muted; font.pixelSize: words.theme.small; Layout.fillWidth: true }
                    Label { text: words.p.progress || ""; color: words.theme.muted; font.pixelSize: words.theme.small }
                    // Hear the card's word (the owner's request, 2026-12-15: "add text so speech").
                    IconButton {
                        objectName: "cardHear"
                        theme: words.theme
                        iconName: "speaker"
                        text: qsTr("Hear Pronunciation")
                        onClicked: words.app.hearWord(words.p.wordId || 0)
                    }
                    // Marks the card's word (Starred Words Only, the Word List); a card is never marked by itself.
                    IconButton {
                        objectName: "cardStar"
                        theme: words.theme
                        iconName: "star"
                        text: words.p.starred === true ? qsTr("Unstar") : qsTr("Star")
                        filled: words.p.starred === true
                        iconColor: words.p.starred === true ? words.theme.accent : words.theme.muted
                        onClicked: words.app.starCard()
                    }
                    // The session's commands in a menu (the owner's request, 2026-12-16: the big buttons under the card
                    // took too much room): Practice Menu (the session kept: Continue Practice comes back here), Restart
                    // (all the cards, or the starred ones), End Session, and how the cards work (no hint under the card).
                    IconButton {
                        id: sessionButton
                        objectName: "sessionMenuButton"
                        theme: words.theme
                        iconName: "more"
                        filled: true
                        text: qsTr("Session")
                        onClicked: sessionMenu.popup(sessionButton, sessionButton.width - sessionMenu.width, sessionButton.height)
                        Menu {
                            id: sessionMenu
                            objectName: "sessionMenu"
                            onAboutToShow: restartStarred.enabled = words.app.starredCards() > 0
                            MenuItem {
                                objectName: "practiceMenu"
                                text: qsTr("Practice Menu")
                                onTriggered: words.app.showPracticeMenu()
                            }
                            MenuItem {
                                objectName: "restartAll"
                                text: qsTr("Restart: All Cards")
                                onTriggered: words.app.restartPractice(false)
                            }
                            MenuItem {
                                id: restartStarred
                                objectName: "restartStarred"
                                text: qsTr("Restart: Starred Cards Only")
                                onTriggered: words.app.restartPractice(true)
                            }
                            MenuItem {
                                objectName: "endSession"
                                text: qsTr("End Session")
                                onTriggered: words.app.endPractice()
                            }
                            MenuSeparator {}
                            MenuItem {
                                objectName: "cardsHelp"
                                text: qsTr("How the Cards Work")
                                onTriggered: cardsHelp.open()
                            }
                        }
                    }
                }
                // The card (the owner's requests, 2026-11-29 and 30, and 2026-12-13): a tap on it turns it over, the next
                // tap back; a tap beside it (the strips at the screen's sides) brings the card before (left) or the next
                // (right), as a swipe does (left: the next card, right: the one before), turned over or not. A tap on
                // the card never changes the card (the owner's report, 2026-12-13: a tap near its sides did). Nothing
                // is rated.
                Item {
                    id: cardArea
                    objectName: "cardArea"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    property real dx: 0
                    readonly property real edge: 32   // each strip beside the card
                    readonly property real threshold: width * 0.28
                    function swipe(right) {
                        // Right: the card before (none at the first: it springs back).
                        if (right && words.p.first === true) {
                            words.app.swipeCard(false)
                            springBack.start()
                            return
                        }
                        // Next Card's animation None: the card changes at once, nothing flies away.
                        if ((words.app.options.cardNext || "slide") === "none") {
                            cardArea.dx = 0
                            words.app.swipeCard(!right)
                            return
                        }
                        away.right = right
                        away.start()
                    }
                    // Beside the card: the card before (left) and the next one (right).
                    Item {
                        objectName: "cardEdgeLeft"
                        x: 0
                        width: cardArea.edge
                        height: parent.height
                        TapHandler { onTapped: if (words.p.first !== true) words.goCard(false) }
                    }
                    Item {
                        objectName: "cardEdgeRight"
                        x: cardArea.width - cardArea.edge
                        width: cardArea.edge
                        height: parent.height
                        TapHandler { onTapped: words.goCard(true) }
                    }
                    Rectangle {
                        id: face
                        objectName: "cardFace"
                        width: parent.width - 2 * cardArea.edge
                        height: parent.height
                        x: cardArea.edge + cardArea.dx
                        rotation: cardArea.dx / 40
                        radius: 16
                        color: words.theme.surface
                        border.color: words.theme.line
                        border.width: 1
                // The card's words; a long answer side scrolls. The tap that turns the card over is in here, on all of the
                // card: below the scrolling, which took the tap (a long answer side couldn't be turned back; the owner's
                // report, 2026-12-13).
                Flickable {
                    id: cardFlick
                    anchors.fill: parent
                    anchors.margins: 1   // inside the border
                    contentWidth: width
                    contentHeight: cardContent.height
                    flickableDirection: Flickable.VerticalFlick
                    interactive: contentHeight > height + 1   // only a long card scrolls
                    clip: true
                    Item {
                        id: cardContent
                        width: cardFlick.width
                        height: Math.max(cardFlick.height, card.implicitHeight + 30)
                        TapHandler {
                            objectName: "cardTap"
                            onTapped: words.flipCard()
                        }
                    ColumnLayout {
                        id: card
                        objectName: "cardColumn"
                        x: 15
                        y: 15
                        width: cardContent.width - 30
                        spacing: 10
                        // Practice › Card Text (the owner's request, 2026-12-15): a font (Literata at first) and a size for
                        // all of the card's text.
                        readonly property string family: (words.app.options.cardFont || "").length > 0 ? words.app.options.cardFont : words.theme.serif
                        readonly property real chosen: (words.app.options.cardTextPct || 100) / 100
                        readonly property real scale: chosen * fit
                        // Smaller text for a card that wouldn't fit (the owner's report, 2026-12-16: a long answer
                        // side had to be scrolled to be read): its words made smaller until they all show, down to
                        // half the size chosen; only past that does the card scroll.
                        property real fit: 1
                        function refit() {
                            fit = 1
                            const room = cardFlick.height - 30
                            if (room <= 0) return
                            for (let i = 0; i < 12; ++i) {
                                card.ensurePolished()
                                const need = card.implicitHeight
                                if (need <= room || fit <= 0.5) break
                                fit = Math.max(0.5, fit * Math.min(0.97, Math.max(0.8, Math.sqrt(room / need))))
                            }
                        }
                        onChosenChanged: refit()
                        onFamilyChanged: refit()
                        Connections {
                            target: words
                            function onPChanged() { card.refit() }
                        }
                        Connections {
                            target: cardFlick
                            function onHeightChanged() { card.refit() }
                            function onWidthChanged() { card.refit() }
                        }
                        Label {
                            objectName: "cardFront"
                            Layout.fillWidth: true
                            Layout.topMargin: 24
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: words.p.front || ""
                            font.family: card.family
                            font.pixelSize: Math.round((words.p.frontIsLong ? 19 : 30) * card.scale)
                            color: words.theme.fg
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            visible: text.length > 0
                            text: words.p.frontDetail || ""
                            font.pixelSize: Math.round(words.theme.small * card.scale)
                            color: words.theme.muted
                        }
                        // The sentence, the word in it marked (the owner's request, 2026-12-15): rich text, for its tint.
                        Text {
                            objectName: "cardFrontSentence"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            visible: text.length > 0
                            textFormat: Text.RichText
                            text: words.p.frontSentence || ""
                            font.family: card.family
                            font.pixelSize: Math.round(words.theme.body * card.scale)
                            color: words.theme.fg
                        }
                        Rectangle { Layout.fillWidth: true; Layout.topMargin: 8; height: 1; color: words.theme.line; visible: words.p.revealed === true }
                        // Type the Answer: how the typed answer went.
                        Label {
                            objectName: "cardVerdict"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            visible: words.p.revealed === true && (words.p.verdict || "").length > 0
                            text: words.p.verdict || ""
                            font.pixelSize: Math.round(words.theme.body * card.scale)
                            font.weight: Font.DemiBold
                            color: words.p.suggested >= 3 ? words.theme.accent : words.theme.fg
                        }
                        Label {
                            objectName: "cardBack"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            visible: words.p.revealed === true
                            text: words.p.back || ""
                            font.family: card.family
                            font.pixelSize: Math.round(22 * card.scale)
                            color: words.theme.accent
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            visible: words.p.revealed === true && text.length > 0
                            text: words.p.backDetail || ""
                            font.pixelSize: Math.round(words.theme.small * card.scale)
                            color: words.theme.fg
                        }
                        Text {
                            objectName: "cardBackSentence"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            visible: words.p.revealed === true && text.length > 0
                            textFormat: Text.RichText
                            text: words.p.backSentence || ""
                            font.family: card.family
                            font.pixelSize: Math.round(words.theme.body * card.scale)
                            color: words.theme.fg
                        }
                        Label {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            visible: words.p.revealed === true && text.length > 0
                            text: words.p.source || ""
                            font.pixelSize: Math.round(12 * card.scale)
                            color: words.theme.muted
                        }
                    }
                    }
                }
                    }
                    // The card turning (animateCard): over the card, its pictures before and after.
                    CardTurn {
                        id: turnLayer
                        objectName: "cardTurn"
                        x: cardArea.edge
                        width: face.width
                        height: face.height
                        visible: false
                        z: 5
                        background: words.theme.bg
                        line: words.theme.line
                        dark: words.theme.dark === true
                    }
                    NumberAnimation {
                        id: turnAnim
                        target: turnLayer
                        property: "progress"
                        from: 0
                        to: 1
                        onFinished: turnLayer.visible = false
                    }
                    DragHandler {
                        id: drag
                        target: null
                        xAxis.enabled: true
                        yAxis.enabled: false
                        onActiveTranslationChanged: if (active) cardArea.dx = activeTranslation.x
                        onActiveChanged: {
                            if (active) return
                            if (cardArea.dx > cardArea.threshold) cardArea.swipe(true)
                            else if (cardArea.dx < -cardArea.threshold) cardArea.swipe(false)
                            else springBack.start()
                        }
                    }
                    NumberAnimation { id: springBack; target: cardArea; property: "dx"; to: 0; duration: 160; easing.type: Easing.OutCubic }
                    SequentialAnimation {
                        id: away
                        property bool right: true
                        NumberAnimation { target: cardArea; property: "dx"; to: away.right ? cardArea.width * 1.4 : -cardArea.width * 1.4; duration: 170; easing.type: Easing.InCubic }
                        ScriptAction { script: { words.app.swipeCard(!away.right); cardArea.dx = 0 } }
                    }
                }
                // Type the Answer (as on the desktop): a field and Check instead of Show Answer.
                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 20
                    Layout.rightMargin: 20
                    visible: words.p.revealed !== true && words.p.typed === true
                    TextField {
                        id: answer
                        objectName: "cardAnswer"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Type the Answer")
                        inputMethodHints: Qt.ImhNoPredictiveText
                        onAccepted: words.checkAnswer()
                    }
                    Button {
                        objectName: "checkAnswer"
                        text: qsTr("Check")
                        highlighted: true
                        onClicked: words.checkAnswer()
                    }
                }
            }
            // How the cards work: from the session's menu (the owner's request, 2026-12-16: not under the card).
            Dialog {
                id: cardsHelp
                objectName: "cardsHelpDialog"
                anchors.centerIn: parent
                width: Math.min(parent.width - 32, 420)
                modal: true
                title: qsTr("How the Cards Work")
                standardButtons: Dialog.Close
                Label {
                    objectName: "cardsHelpText"
                    width: Math.min(words.width - 32, 420) - 48   // the dialog's width less its padding (bound to it: a loop)
                    wrapMode: Text.Wrap
                    color: words.theme.fg
                    text: qsTr("Tap the card to turn it over, and again to turn it back.") + "\n\n"
                          + qsTr("Tap left of the card for the card before, right of it for the next; or swipe the card to the left for the next, to the right for the one before.") + "\n\n"
                          + qsTr("Under the book, drag the bar at the top of the cards to make them taller or shorter; drag or flick it all the way up to cover the page, and down again to see it.")
                }
            }
        }

        // ---- Word List: search, book and order on top (as on the desktop), then the words. A tap on a word: Show
        // in Book, Change Meaning, Start Over.
        ColumnLayout {
            spacing: 0
            // Search, book and order: in front of the list, on the page's own color, so no row shows through above
            // them while the list scrolls (the owner's screenshot, 2026-11-29). One drop-down a row: "Recently Looked
            // Up" fits a phone's width.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: filters.implicitHeight + 24
                z: 2
                color: words.theme.bg
            ColumnLayout {
                id: filters
                x: 12
                y: 12
                width: parent.width - 24
                spacing: 8
                TextField {
                    objectName: "wordSearch"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Search Words and Meanings")
                    inputMethodHints: Qt.ImhNoPredictiveText
                    text: words.app.options.wordSearch || ""
                    onTextEdited: words.app.setOption("wordSearch", text)
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    ComboBox {
                        id: listBook
                        objectName: "wordBook"
                        Layout.fillWidth: true
                        textRole: "title"
                        valueRole: "id"
                        model: { const n = words.app ? words.app.wordCount : 0; return [{"id": 0, "title": qsTr("All Books")}].concat(words.app ? words.app.wordBooks() : []) }
                        Component.onCompleted: currentIndex = Math.max(0, indexOfValue(words.app.options.wordBook))
                        onModelChanged: currentIndex = Math.max(0, indexOfValue(words.app.options.wordBook))
                        onActivated: { words.chosen = []; words.app.setOption("wordBook", currentValue) }
                        Connections {
                            target: words.app
                            function onOptionsChanged() { listBook.currentIndex = Math.max(0, listBook.indexOfValue(words.app.options.wordBook)) }
                        }
                    }
                    // A deck shown: practised, renamed or deleted (its words stay).
                    RowLayout {
                        objectName: "deckRow"
                        Layout.fillWidth: true
                        readonly property int deckId: (words.app.options.wordBook || 0) <= -1000 ? -1000 - words.app.options.wordBook : 0
                        visible: deckId > 0
                        spacing: 4
                        Item { Layout.fillWidth: true }
                        Button {
                            objectName: "deckPractice"
                            flat: true
                            text: qsTr("Practice")
                            // Two or more words (the owner's rule, 2026-12-15): a deck of one word isn't practised.
                            enabled: {
                                words.app.wordCount
                                const d = words.app.decks().find(x => x.id === parent.deckId)
                                return d !== undefined && d.words >= 2
                            }
                            onClicked: {
                                words.app.setOption("practiceBook", words.app.options.wordBook)
                                words.tab = 0
                                words.app.startPractice()
                            }
                        }
                        Button {
                            objectName: "deckRename"
                            flat: true
                            text: qsTr("Rename…")
                            onClicked: {
                                const d = words.app.decks().find(function(x) { return x.id === parent.deckId })
                                deckName.ask("rename", parent.deckId, d ? d.name : "")
                            }
                        }
                        Button {
                            objectName: "deckDelete"
                            flat: true
                            text: qsTr("Delete Deck")
                            onClicked: deckDelete.open()
                        }
                    }
                    // Words just added to a deck: that deck practised from here.
                    RowLayout {
                        objectName: "deckAddedRow"
                        Layout.fillWidth: true
                        visible: words.addedDeck > 0
                        spacing: 4
                        Label {
                            objectName: "deckAddedText"
                            Layout.fillWidth: true
                            text: words.addedText
                            elide: Text.ElideRight
                            font.pixelSize: 13
                            color: words.theme.muted
                        }
                        Button {
                            objectName: "deckAddedPractice"
                            flat: true
                            text: qsTr("Practice It")
                            onClicked: words.practiceAddedDeck()
                        }
                        Button {
                            objectName: "deckAddedClose"
                            flat: true
                            text: qsTr("Close")
                            onClicked: words.addedDeck = 0
                        }
                    }
                    // The order once each, and its direction as an arrow beside it (the owner's request, 2026-12-10, as on
                    // the desktop: "just make the asc/desc a toggle so we can cut the drop down options in half").
                    RowLayout {
                        id: sortRow
                        objectName: "wordSortRow"
                        Layout.fillWidth: true
                        spacing: 4
                        // {box: the entry, up: ascending key, down: descending key}; one direction: the same key.
                        readonly property var orders: [
                            {"box": "recent", "up": "recent", "down": "recent", "label": qsTr("Recently Looked Up")},
                            {"box": "newest", "up": "oldest", "down": "newest", "label": qsTr("Date Added")},
                            {"box": "az", "up": "az", "down": "za", "label": qsTr("Word")},
                            {"box": "meaning", "up": "meaning", "down": "meaning-za", "label": qsTr("Meaning")},
                            {"box": "book", "up": "book", "down": "book-reverse", "label": qsTr("Book Order")},
                            {"box": "lookups", "up": "lookups-least", "down": "lookups", "label": qsTr("Times Looked Up")},
                            {"box": "starred", "up": "starred", "down": "starred", "label": qsTr("Starred First")}]
                        readonly property string key: words.app.options.wordListSort || "recent"
                        readonly property int at: {
                            for (let i = 0; i < orders.length; ++i)
                                if (orders[i].up === key || orders[i].down === key) return i
                            return 0
                        }
                        // Plain strings (a var holding the entry didn't always follow `at`, 2026-12-10).
                        readonly property string up: orders[at].up
                        readonly property string down: orders[at].down
                        readonly property bool both: up !== down
                        // The box follows the order kept (the arrow, the desktop by sync), also after a choice in it.
                        onAtChanged: sortBox.currentIndex = at
                        ComboBox {
                            id: sortBox
                            objectName: "wordSort"
                            Layout.fillWidth: true
                            textRole: "label"
                            valueRole: "box"
                            model: sortRow.orders
                            Component.onCompleted: currentIndex = sortRow.at
                            onActivated: (index) => words.app.setOption("wordListSort", sortRow.orders[index].box)
                        }
                        IconButton {
                            objectName: "wordSortDirection"
                            theme: words.theme
                            enabled: sortRow.both
                            opacity: enabled ? 1 : 0.35
                            iconName: !sortRow.both || sortRow.key === sortRow.up ? "sortUp" : "sortDown"
                            text: sortRow.key === sortRow.up ? qsTr("Ascending") : qsTr("Descending")
                            onClicked: words.app.setOption("wordListSort", sortRow.key === sortRow.up ? sortRow.down : sortRow.up)
                        }
                    }
                }
                // The words with no meaning yet, and Find Missing Meanings (as on the desktop): while it runs, how
                // far it got and Stop; then what it found.
                ColumnLayout {
                    id: findRow
                    objectName: "findMeaningsRow"
                    Layout.fillWidth: true
                    spacing: 2
                    readonly property var f: words.app ? words.app.findMeanings : ({})
                    readonly property bool running: f.running === true
                    readonly property int missing: f.missing || 0
                    visible: running || missing > 0 || (f.result || "") !== ""
                    Label {
                        objectName: "findMeaningsResult"
                        Layout.fillWidth: true
                        visible: !findRow.running && (findRow.f.result || "") !== ""
                        text: findRow.f.result || ""
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                        color: words.theme.muted
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: findRow.running || findRow.missing > 0
                        Label {
                            objectName: "findMeaningsStatus"
                            Layout.fillWidth: true
                            text: findRow.running ? qsTr("Finding meanings: %1 of %2").arg(findRow.f.done || 0).arg(findRow.f.total || 0)
                                  : findRow.missing === 1 ? qsTr("1 word without a meaning")
                                  : qsTr("%1 words without a meaning").arg(findRow.missing)
                            wrapMode: Text.Wrap
                            font.pixelSize: 13
                            color: words.theme.muted
                        }
                        Button {
                            objectName: "findMeanings"
                            flat: true
                            text: findRow.running ? qsTr("Stop") : qsTr("Find Missing Meanings")
                            onClicked: findRow.running ? words.app.stopFindingMeanings() : words.app.findMissingMeanings()
                        }
                    }
                }
                // Redefine in Context (as on the desktop): every word's meaning in each sentence it was read in, from
                // Gemini Flash; while it runs, how far it got and Stop.
                RowLayout {
                    id: contextRow
                    objectName: "contextRow"
                    Layout.fillWidth: true
                    readonly property var c: words.app ? words.app.contextPass : ({})
                    readonly property bool running: c.running === true
                    Label {
                        objectName: "contextStatus"
                        Layout.fillWidth: true
                        text: contextRow.c.stopping === true ? (contextRow.c.status || "")
                              : contextRow.running ? (contextRow.c.automatic === true
                                                    ? qsTr("Defining new words in context: %1 of %2").arg(contextRow.c.done || 0).arg(contextRow.c.total || 0)
                                                    : qsTr("Defining in context: %1 of %2 words").arg(contextRow.c.done || 0).arg(contextRow.c.total || 0))
                                                 : (contextRow.c.status || "")
                        visible: text !== ""
                        wrapMode: Text.Wrap
                        font.pixelSize: 13
                        color: words.theme.muted
                    }
                    Item { Layout.fillWidth: true; visible: !(contextRow.running || (contextRow.c.status || "") !== "") }
                    Button {
                        objectName: "contextStart"
                        flat: true
                        text: contextRow.c.stopping === true ? qsTr("Stopping…") : contextRow.running ? qsTr("Stop") : qsTr("Redefine in Context…")
                        enabled: contextRow.c.stopping !== true
                        onClicked: {
                            if (contextRow.running) { words.app.stopContextPass(); return }
                            words.app.countContextPass()
                            contextAsk.open()
                        }
                    }
                }
            }
            }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; z: 2; color: words.theme.line }
        ListView {
            id: list
            objectName: "wordList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: words.app ? words.app.words : []
            delegate: Item {
                id: entry
                required property var modelData
                width: ListView.view.width
                height: col.implicitHeight + 24
                property bool open: false   // its other meanings showing
                property bool placesOpen: false   // its other places showing
                property var places: []           // read when they are opened (wordPlaces)
                // Selected (press and hold, or the word's menu > Select): for practice on their own or a deck.
                readonly property bool isChosen: words.chosen.indexOf(entry.modelData.id) >= 0
                Rectangle {
                    anchors.fill: parent
                    color: entry.isChosen ? Qt.rgba(words.theme.accent.r, words.theme.accent.g, words.theme.accent.b, 0.22)
                           : rowTap.pressed ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent"
                }
                MouseArea {
                    id: rowTap
                    objectName: "wordRow"
                    anchors.fill: parent
                    onClicked: {
                        // While words are selected, a tap selects or unselects; else the word's menu.
                        if (words.chosen.length > 0) { words.toggleChosen(entry.modelData.id); return }
                        wordMenu.wordId = entry.modelData.id
                        wordMenu.meaning = entry.modelData.translation
                        wordMenu.headword = entry.modelData.headword
                        wordMenu.lookups = entry.modelData.lookups
                        wordMenu.popup()
                    }
                    onPressAndHold: words.toggleChosen(entry.modelData.id)
                }
                RowLayout {
                    x: 16
                    y: 12
                    width: parent.width - 24
                    spacing: 8
                    ColumnLayout {
                        id: col
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            Layout.fillWidth: true
                            text: entry.modelData.headword + (entry.modelData.translation ? " — " + entry.modelData.translation : "")
                            wrapMode: Text.Wrap
                            font.family: words.theme.serif
                            font.pixelSize: words.theme.body
                            color: words.theme.fg
                        }
                        // No meaning yet: a tap finds one (Change Meaning; the owner's report, 2026-12-08: "some of
                        // the meanings in my word list are still empty").
                        Label {
                            objectName: "findAMeaning"
                            Layout.fillWidth: true
                            visible: entry.modelData.needsMeaning
                            text: qsTr("No Meaning Yet") + " · " + qsTr("Find a Meaning…")
                            font.pixelSize: 13
                            font.underline: true
                            color: words.theme.accent
                            MouseArea {
                                anchors.fill: parent
                                anchors.margins: -8   // a finger's size
                                onClicked: meaningDialog.openFor(entry.modelData.id, entry.modelData.headword, "")
                            }
                        }
                        // Its other meanings (the owner's request, 2026-12-08, as the desktop's "+N ▾"): opened here; a
                        // tap on one shows it instead (kept over later lookups).
                        Rectangle {
                            objectName: "meaningsButton"
                            visible: entry.modelData.alternatives.length > 0
                            Layout.topMargin: 2
                            Layout.preferredHeight: 26
                            Layout.preferredWidth: chipText.implicitWidth + 20
                            radius: 6
                            color: "transparent"
                            border.color: words.theme.line
                            Label {
                                id: chipText
                                anchors.centerIn: parent
                                text: "+" + entry.modelData.alternatives.length + (entry.open ? " ▴" : " ▾")
                                font.pixelSize: 13
                                color: words.theme.muted
                            }
                            MouseArea {
                                anchors.fill: parent
                                anchors.margins: -8   // a finger's size
                                onClicked: entry.open = !entry.open
                            }
                        }
                        ColumnLayout {
                            objectName: "otherMeanings"
                            Layout.fillWidth: true
                            visible: entry.open
                            spacing: 0
                            Repeater {
                                model: entry.open ? entry.modelData.alternatives : []
                                delegate: ItemDelegate {
                                    id: other
                                    required property string modelData
                                    required property int index
                                    objectName: "otherMeaning" + index
                                    Layout.fillWidth: true
                                    implicitHeight: 42
                                    leftPadding: 4
                                    contentItem: Label {
                                        text: "· " + other.modelData
                                        font.family: words.theme.serif
                                        font.pixelSize: words.theme.body
                                        color: words.theme.fg
                                        elide: Text.ElideRight
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                    onClicked: words.app.chooseWordMeaning(entry.modelData.id, other.modelData)
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Tap a meaning to show it instead.")
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                                color: words.theme.muted
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: entry.modelData.sentence.length > 0
                            text: entry.modelData.sentence
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            font.family: words.theme.serif
                            font.italic: true
                            font.pixelSize: words.theme.small
                            color: words.theme.muted
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label {
                                Layout.fillWidth: true
                                text: entry.modelData.book + (entry.modelData.page ? " · " + qsTr("p. %1").arg(entry.modelData.page) : "")
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                font.pixelSize: 12
                                color: words.theme.muted
                            }
                            // The other places (and books) it was looked up in (the owner's request, 2026-12-10, as the
                            // desktop's "+N ▾" in its Book and Page cells): opened here; a tap on one opens its book there.
                            Rectangle {
                                objectName: "placesButton"
                                visible: entry.modelData.otherPlaces > 0
                                Layout.alignment: Qt.AlignTop
                                Layout.preferredHeight: 26
                                Layout.preferredWidth: placesChip.implicitWidth + 20
                                radius: 6
                                color: "transparent"
                                border.color: words.theme.line
                                Label {
                                    id: placesChip
                                    anchors.centerIn: parent
                                    text: "+" + entry.modelData.otherPlaces + (entry.placesOpen ? " ▴" : " ▾")
                                    font.pixelSize: 13
                                    color: words.theme.muted
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    anchors.margins: -8   // a finger's size
                                    onClicked: {
                                        if (!entry.placesOpen) entry.places = words.app.wordPlaces(entry.modelData.id)
                                        entry.placesOpen = !entry.placesOpen
                                    }
                                }
                            }
                        }
                        ColumnLayout {
                            objectName: "otherPlaces"
                            Layout.fillWidth: true
                            visible: entry.placesOpen
                            spacing: 0
                            Repeater {
                                // Without the one shown above.
                                model: entry.placesOpen ? entry.places.filter(function(p) { return !p.shown }) : []
                                delegate: ItemDelegate {
                                    id: otherPlace
                                    required property var modelData
                                    required property int index
                                    objectName: "otherPlace" + index
                                    Layout.fillWidth: true
                                    implicitHeight: 48
                                    leftPadding: 4
                                    enabled: modelData.here
                                    contentItem: ColumnLayout {
                                        spacing: 0
                                        Label {
                                            Layout.fillWidth: true
                                            text: "· " + otherPlace.modelData.where
                                            font.pixelSize: 13
                                            color: otherPlace.modelData.here ? words.theme.fg : words.theme.muted
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            leftPadding: 10
                                            visible: text !== ""
                                            text: otherPlace.modelData.here ? otherPlace.modelData.sentence : qsTr("This book isn't in the library on this device.")
                                            font.pixelSize: 12
                                            font.italic: otherPlace.modelData.here
                                            color: words.theme.muted
                                            elide: Text.ElideRight
                                        }
                                    }
                                    onClicked: {
                                        words.app.showWordPlace(entry.modelData.id, otherPlace.modelData.index)
                                        words.closeRequested()
                                    }
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Tap a place to open the book there.")
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                                color: words.theme.muted
                            }
                        }
                    }
                    IconButton {
                        Layout.alignment: Qt.AlignTop
                        theme: words.theme
                        iconName: "star"
                        text: entry.modelData.starred ? qsTr("Unstar") : qsTr("Star")
                        filled: entry.modelData.starred
                        iconColor: entry.modelData.starred ? words.theme.accent : words.theme.muted
                        onClicked: words.app.setWordStarred(entry.modelData.id, !entry.modelData.starred)
                    }
                    IconButton {
                        Layout.alignment: Qt.AlignTop
                        theme: words.theme
                        iconName: "trash"
                        iconColor: words.theme.muted
                        text: qsTr("Delete")
                        onClicked: words.app.removeWord(entry.modelData.id)
                    }
                }
                Rectangle { anchors.bottom: parent.bottom; x: 16; width: parent.width - 32; height: 1; color: words.theme.line }
            }
            Label {
                anchors.centerIn: parent
                width: parent.width - 48
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                // The empty list's text in title case (the owner's rule), then how to fill it.
                text: (words.app.options.wordSearch || "").length > 0 ? qsTr("No Matching Words")
                      : qsTr("No Words Yet") + "\n" + qsTr("Press and hold a word while reading, then pick a highlight color.")
                color: words.theme.muted
            }
        }
        // Words selected: practised on their own now, added to a deck, or (a deck shown) taken out of it.
        Rectangle {
            objectName: "chosenBar"
            Layout.fillWidth: true
            Layout.preferredHeight: chosenRow.implicitHeight + 16
            visible: words.chosen.length > 0
            color: words.theme.pop
            Rectangle { width: parent.width; height: 1; color: words.theme.line }
            // How many on top, the buttons under it (four buttons left no room for the count beside them).
            ColumnLayout {
                id: chosenRow
                x: 12
                y: 8
                width: parent.width - 24
                spacing: 0
                readonly property int deckId: (words.app.options.wordBook || 0) <= -1000 ? -1000 - words.app.options.wordBook : 0
                Label {
                    objectName: "chosenCount"
                    Layout.fillWidth: true
                    // One word alone isn't practised (the owner's rule, 2026-12-10): Practice shows from two.
                    text: words.chosen.length === 1 ? qsTr("1 Selected: select another to practice them")
                                                    : qsTr("%1 Selected").arg(words.chosen.length)
                    font.pixelSize: 13
                    color: words.theme.muted
                    elide: Text.ElideRight
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Button { objectName: "chosenPractice"; flat: true; visible: words.chosen.length > 1; text: qsTr("Practice"); onClicked: words.practiceChosen() }
                    Button { objectName: "chosenAdd"; flat: true; text: qsTr("Add to Deck"); onClicked: deckPicker.open() }
                    Button {
                        objectName: "chosenRemove"
                        flat: true
                        visible: chosenRow.deckId > 0
                        text: qsTr("Remove")
                        onClicked: { words.app.removeFromDeck(chosenRow.deckId, words.chosen); words.chosen = [] }
                    }
                    Item { Layout.fillWidth: true }
                    Button { objectName: "chosenCancel"; flat: true; text: qsTr("Cancel"); onClicked: words.chosen = [] }
                }
            }
        }
        }

        // ---- Translate (as on the desktop's Practice): type or paste, the translation below it.
        TranslatePane {
            app: words.app
            theme: words.theme
        }
    }
}
