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
    signal speakRequested()   // Speak: a screen of its own (SpeakPage)
    readonly property var p: app ? app.practice : ({})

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
        font.pixelSize: words.theme.px(12)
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
            font.pixelSize: words.theme.px(12)
        }
    }
    // ---- Practice's start page, redesigned (the owner, 2026-12-16; signed off on mock-ups): its choices in rounded
    // sections that fold (a tap on the title) and are moved into any order (hold the title, then drag), as the
    // desktop's framed sections.
    // The sections in the order kept (ids the settings don't name: after the others, in the usual order).
    function sectionOrder() {
        const all = ["what", "cards", "advanced"]
        const kept = ((app ? app.options.practiceCardOrder : []) || []).filter((s) => all.indexOf(s) >= 0)
        return kept.concat(all.filter((s) => kept.indexOf(s) < 0))
    }
    function toggleSection(sid) {
        let folded = ((app.options.practiceCardsFolded || []).slice()).filter((s) => s !== sid)
        if ((app.options.practiceCardsFolded || []).indexOf(sid) < 0) folded.push(sid)
        app.setOption("practiceCardsFolded", folded)
    }
    component FoldSection: Rectangle {
        id: sec
        property string sid
        property string title
        property string summary: ""
        property Item board                      // the sections' holder: it knows each one's place
        default property alias content: secBody.data
        readonly property bool folded: ((words.app ? words.app.options.practiceCardsFolded : []) || []).indexOf(sid) >= 0
        property bool dragging: false
        property real dragY: 0
        objectName: "section-" + sid
        width: parent ? parent.width : 0
        height: secColumn.implicitHeight
        radius: 20
        color: words.theme.surface
        border.color: dragging ? words.theme.accent : "transparent"
        z: dragging ? 5 : 0
        opacity: dragging ? 0.94 : 1
        y: dragging ? dragY : (board ? board.yOf(sid) : 0)
        Behavior on y {
            enabled: !sec.dragging && sec.board !== null && sec.board.settled
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }
        Column {
            id: secColumn
            width: parent.width
            Item {
                width: parent.width
                height: 52
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 12
                    spacing: 10
                    Label {
                        text: sec.title
                        font.pixelSize: words.theme.px(12)
                        font.weight: Font.DemiBold
                        font.letterSpacing: 1
                        color: words.theme.muted
                    }
                    Label {
                        objectName: "sectionSummary-" + sec.sid
                        Layout.fillWidth: true
                        visible: sec.folded
                        text: sec.summary
                        elide: Text.ElideRight
                        font.pixelSize: words.theme.px(12)
                        color: words.theme.muted
                    }
                    Item { Layout.fillWidth: true; visible: !sec.folded }
                    Icon {
                        name: sec.folded ? "chevronDown" : "chevronUp"
                        color: words.theme.muted
                        Layout.preferredWidth: 20
                        Layout.preferredHeight: 20
                    }
                }
                MouseArea {
                    objectName: "sectionBar-" + sec.sid
                    anchors.fill: parent
                    property real grabY: 0
                    function end() {
                        if (!sec.dragging) return
                        sec.dragging = false
                        preventStealing = false
                        words.app.setOption("practiceCardOrder", sec.board.sectionIds)
                    }
                    onClicked: words.toggleSection(sec.sid)
                    onPressAndHold: (mouse) => {
                        grabY = mouse.y
                        sec.dragY = sec.y
                        sec.dragging = true
                        preventStealing = true
                        words.app.haptic("tick")
                    }
                    onPositionChanged: (mouse) => {
                        if (!sec.dragging) return
                        const at = mapToItem(sec.board, mouse.x, mouse.y)
                        sec.dragY = Math.max(-12, Math.min(sec.board.height - sec.height + 12, at.y - grabY))
                        sec.board.dragged(sec.sid, at.y)   // where the finger is: a tall section goes above a short one too
                    }
                    onReleased: end()
                    onCanceled: end()
                }
            }
            ColumnLayout {
                id: secBody
                visible: !sec.folded
                x: 16
                width: parent.width - 32
                spacing: 12
            }
            Item { visible: !sec.folded; width: 1; height: 16 }
        }
    }
    // One of two (Show First: Spanish | English; Answer: Turn the Card | Type It): a pill sliding to the one chosen.
    component Segments: Rectangle {
        id: seg
        property var labels: []
        property var names: []
        property int current: 0
        signal picked(int index)
        Layout.fillWidth: true
        implicitHeight: 44
        radius: 22
        color: words.theme.pop
        border.color: words.theme.line
        Rectangle {
            x: 4 + seg.current * ((seg.width - 8) / Math.max(1, seg.labels.length))
            y: 4
            width: (seg.width - 8) / Math.max(1, seg.labels.length)
            height: seg.height - 8
            radius: height / 2
            color: words.theme.accent
            Behavior on x { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        }
        Row {
            x: 4
            y: 4
            Repeater {
                model: seg.labels
                delegate: AbstractButton {
                    required property string modelData
                    required property int index
                    objectName: seg.names[index] || ""
                    width: (seg.width - 8) / Math.max(1, seg.labels.length)
                    height: seg.height - 8
                    checkable: true
                    checked: seg.current === index
                    background: Item {}
                    contentItem: Label {
                        text: modelData
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        font.pixelSize: words.theme.small + 1
                        font.weight: Font.DemiBold
                        color: seg.current === index ? words.theme.accentText : words.theme.fg
                    }
                    onClicked: seg.picked(index)
                }
            }
        }
    }
    // A choice that is on or off: its words (and what it does) at the left, its switch at the right.
    component SwitchRow: RowLayout {
        id: row
        property string text
        property string hint: ""
        property string name: ""
        property alias checked: rowSwitch.checked
        signal toggled(bool on)
        Layout.fillWidth: true
        spacing: 12
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Label { Layout.fillWidth: true; text: row.text; wrapMode: Text.Wrap; color: words.theme.fg; font.pixelSize: words.theme.body }
            Label {
                objectName: row.name + "Hint"
                Layout.fillWidth: true
                visible: row.hint !== ""
                text: row.hint
                wrapMode: Text.Wrap
                color: words.theme.muted
                font.pixelSize: words.theme.px(12)
            }
        }
        Switch {
            id: rowSwitch
            objectName: row.name
            Accessible.name: row.text
            onToggled: row.toggled(checked)
        }
    }
    // A choice's name over its list.
    component FieldName: Label {
        font.pixelSize: words.theme.px(12)
        color: words.theme.muted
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
                font.pixelSize: words.theme.px(12)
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
                        // Its arrow is drawn (the phone's fonts lack ▸ and ▾: they showed as boxes; the owner's report of
                        // the "+1" chip below, 2026-12-20).
                        contentItem: RowLayout {
                            spacing: 4
                            readonly property string text: groupName.text   // what the row says, for the tests
                            Icon {
                                objectName: "meaningGroupArrow"
                                Layout.preferredWidth: 16
                                Layout.preferredHeight: 16
                                name: group.modelData.folded ? "chevronRight" : "chevronDown"
                                color: words.theme.fg
                            }
                            Label {
                                id: groupName
                                Layout.fillWidth: true
                                readonly property string name: group.modelData.asking ? qsTr("%1 · Asking…").arg(group.modelData.label) : group.modelData.label
                                text: group.modelData.folded && group.modelData.meanings.length > 0
                                      ? qsTr("%1 (%2)").arg(name).arg(group.modelData.meanings.length) : name
                                font.weight: Font.DemiBold
                                color: words.theme.fg
                                elide: Text.ElideRight
                            }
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
                        font.pixelSize: words.theme.px(13)
                        color: words.theme.muted
                    }
                }
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Engines that are off or not set up aren't asked (Settings).")
                wrapMode: Text.Wrap
                font.pixelSize: words.theme.px(12)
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
    // Add Missing Highlights: the words, the latest highlight first, asked before anything is added.
    Dialog {
        id: missingAsk
        objectName: "missingHighlightsAsk"
        anchors.centerIn: parent
        width: parent.width - 32
        modal: true
        title: qsTr("Add Missing Highlights")
        // By book, a check box on each book and each word, all ticked (the owner's choice, 2026-12-18).
        property var items: []
        property var ticked: ({})   // index -> true while ticked
        onItemsChanged: {
            const t = {}
            for (const it of items) t[it.index] = true
            ticked = t
        }
        readonly property var chosen: {
            const out = []
            for (const it of items) if (ticked[it.index] === true) out.push(it.index)
            return out
        }
        function bookState(book) {
            let on = 0, all = 0
            for (const it of items) if (it.book === book) { ++all; if (ticked[it.index] === true) ++on }
            return on === 0 ? Qt.Unchecked : on === all ? Qt.Checked : Qt.PartiallyChecked
        }
        function setBook(book, on) {
            const t = Object.assign({}, ticked)
            for (const it of items) if (it.book === book) t[it.index] = on
            ticked = t
        }
        function setWord(index, on) {
            const t = Object.assign({}, ticked)
            t[index] = on
            ticked = t
        }
        function bookCount(book) {
            let n = 0
            for (const it of items) if (it.book === book) ++n
            return n
        }
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: words.theme.fg
                text: qsTr("These words were highlighted while Add Highlighted Words to the Word List was off. They join the Word List dated by their highlight. A copy of the library is made first, and Undo takes them away again.")
            }
            ListView {
                objectName: "missingHighlightsList"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, words.height - 320)
                clip: true
                model: missingAsk.items
                section.property: "book"
                section.delegate: CheckBox {
                    required property string section
                    objectName: "missingBook"
                    width: ListView.view.width
                    text: qsTr("%1 (%2)").arg(section).arg(missingAsk.bookCount(section))
                    font.bold: true
                    tristate: true
                    checkState: missingAsk.bookState(section)
                    nextCheckState: function() { return checkState === Qt.Checked ? Qt.Unchecked : Qt.Checked }
                    onClicked: missingAsk.setBook(section, checkState === Qt.Checked)
                }
                delegate: CheckBox {
                    required property var modelData
                    objectName: "missingWord"
                    width: ListView.view.width
                    leftPadding: 28
                    checked: missingAsk.ticked[modelData.index] === true
                    text: modelData.text + "  ·  " + modelData.date
                    onClicked: missingAsk.setWord(modelData.index, checked)
                }
            }
        }
        footer: DialogButtonBox {
            Button { objectName: "missingHighlightsCancel"; text: qsTr("Cancel"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
            Button {
                objectName: "missingHighlightsConfirm"
                enabled: missingAsk.chosen.length > 0
                text: missingAsk.chosen.length === 1 ? qsTr("Add 1 Word") : qsTr("Add %1 Words").arg(missingAsk.chosen.length)
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
        }
        onAccepted: words.app.addMissingHighlights(chosen)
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
                font.pixelSize: words.theme.px(13)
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
        // Lock the Page While Practicing (the owner's request, 2026-12-18), here in the practice panel's header, not in
        // the book's menu (the owner's request, 2026-12-20: "I want the lock or unlock button to only appear on the
        // practice menu instead of the book menu"; on the phone only: the computer keeps its lock left of Search). A
        // closed lock in the accent color while the page is locked, an open one while it turns.
        IconButton {
            objectName: "lockButton"
            visible: words.docked
            anchors.right: parent.right
            anchors.rightMargin: 94
            anchors.verticalCenter: parent.verticalCenter
            theme: words.theme
            readonly property bool locked: words.app.options.lockPageWhilePracticing !== false
            iconName: locked ? "lock" : "unlock"
            text: locked ? qsTr("Page Locked While Practicing: Tap to Let It Turn") : qsTr("Lock the Page While Practicing")
            iconColor: locked ? words.theme.accent : words.theme.fg
            onClicked: words.app.setOption("lockPageWhilePracticing", !locked)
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
                Layout.rightMargin: words.docked ? 142 : 12   // docked: room for the lock, Move and Close
                Layout.topMargin: words.docked ? 4 : 0
                Layout.bottomMargin: 6
                radius: height / 2   // a pill, as the buttons (the mock-ups of 2026-12-16)
                color: words.theme.pop
                border.color: words.theme.line
                readonly property real segment: (width - 8) / 3
                // Their names in one size, small enough for the longest; under a readable size in two lines instead.
                readonly property var names: [qsTr("Practice"), qsTr("Word List"), qsTr("Translate")]
                readonly property int usual: words.theme.small + 1
                readonly property real longest: names.reduce((w, t) => Math.max(w, tabWords.advanceWidth(t)), 1)
                readonly property real longestWord: names.join(" ").split(" ").reduce((w, t) => Math.max(w, tabWords.advanceWidth(t)), 1)
                readonly property int oneLine: Math.floor(usual * Math.min(1, (segment - 12) / longest))
                readonly property bool twoLines: oneLine < 11
                readonly property bool withIcons: segment - 10 >= 18 + 6 + longest   // for all three, or for none
                readonly property int namePx: twoLines ? Math.max(9, Math.min(12, Math.floor(usual * (segment - 12) / longestWord))) : oneLine
                FontMetrics { id: tabWords; font.family: Qt.application.font.family; font.pixelSize: sections.usual; font.weight: Font.DemiBold }
                Rectangle {
                    objectName: "sectionPill"
                    x: 4 + words.tab * sections.segment
                    y: 4
                    width: sections.segment
                    height: sections.height - 8
                    radius: height / 2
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
                                readonly property bool withIcon: sections.withIcons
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
                                        font.pixelSize: sections.namePx
                                        wrapMode: sections.twoLines ? Text.WordWrap : Text.NoWrap
                                        maximumLineCount: 2
                                        lineHeight: sections.twoLines ? 0.9 : 1
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                        horizontalAlignment: Text.AlignHCenter
                                        color: words.tab === index ? words.theme.accentText : words.theme.muted
                                    }
                                }
                            }
                            onClicked: {
                                // Word List tapped while it shows: back to the top of the words, where the search and
                                // the filters are (they scroll away with the list).
                                if (index === 1 && words.tab === 1) list.positionViewAtBeginning()
                                words.tab = index
                            }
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
                x: 16
                y: 18
                width: parent.width - 32
                spacing: 12
                // How many cards, and Start Practice, at the top (the mock-up the owner signed off, 2026-12-16).
                Rectangle {
                    objectName: "practiceStartCard"
                    Layout.fillWidth: true
                    implicitHeight: startColumn.implicitHeight + 36
                    radius: 20
                    color: words.theme.surface
                    ColumnLayout {
                        id: startColumn
                        x: 18
                        y: 18
                        width: parent.width - 36
                        spacing: 12
                        // After a session: how it went, in the count's place.
                        Label {
                            objectName: "practiceSummary"
                            Layout.fillWidth: true
                            visible: (words.p.summary || "").length > 0
                            wrapMode: Text.Wrap
                            text: words.p.summary || ""
                            font.pixelSize: words.theme.body
                            color: words.theme.fg
                        }
                        RowLayout {
                            objectName: "practiceCount"
                            Layout.fillWidth: true
                            visible: (words.p.summary || "").length === 0
                            spacing: 8
                            Label {
                                text: Number(words.p.cards || 0).toLocaleString(Qt.locale(), 'f', 0)
                                font.pixelSize: words.theme.px(32)
                                font.weight: Font.Bold
                                color: words.theme.fg
                            }
                            Label {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignBaseline
                                text: words.p.cards === 1 ? qsTr("card to practice") : qsTr("cards to practice")
                                elide: Text.ElideRight
                                font.pixelSize: words.theme.body + 1
                                color: words.theme.muted
                            }
                        }
                        // Continue Practice: the session left with Practice Menu (or Back), at the same card.
                        Button {
                            id: continueButton
                            objectName: "continuePractice"
                            Layout.fillWidth: true
                            implicitHeight: 48
                            visible: words.p.atMenu === true
                            text: qsTr("Continue Practice")
                            highlighted: true
                            font.pixelSize: words.theme.body + 1
                            font.weight: Font.Medium
                            contentItem: Label { text: continueButton.text; font: continueButton.font; color: words.theme.accentText; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                            onClicked: words.app.continuePractice()
                        }
                        Button {
                            id: startButton
                            objectName: "startPractice"
                            Layout.fillWidth: true
                            implicitHeight: 48
                            text: qsTr("Start Practice")
                            highlighted: words.p.atMenu !== true
                            enabled: (words.p.cards || 0) > 0 && words.p.tooFew !== true
                            font.pixelSize: words.theme.body + 1
                            font.weight: Font.Medium
                            contentItem: Label {
                                text: startButton.text
                                font: startButton.font
                                color: startButton.highlighted ? words.theme.accentText : words.theme.fg
                                opacity: startButton.enabled ? 1 : 0.6
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                            onClicked: words.app.startPractice()
                        }
                        // A deck of one word isn't practised (the owner's rule, 2026-12-15).
                        Label {
                            objectName: "practiceTooFew"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            visible: words.p.tooFew === true
                            text: qsTr("A deck needs two or more words to practice.")
                            font.pixelSize: words.theme.small
                            color: words.theme.muted
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            visible: (words.p.words || 0) === 0
                            text: qsTr("Words highlighted while reading become flashcards here.")
                            font.pixelSize: words.theme.small
                            color: words.theme.muted
                        }
                    }
                }
                // Speak: saying the words' sentences aloud, or a conversation (the owner's request, 2026-12-28).
                AbstractButton {
                    id: speakButton
                    objectName: "openSpeak"
                    Layout.fillWidth: true
                    implicitHeight: Math.max(64, speakFace.implicitHeight + 24)
                    Accessible.name: qsTr("Speak")
                    onClicked: words.speakRequested()
                    background: Rectangle { radius: 20; color: speakButton.pressed ? Qt.darker(words.theme.surface, 1.08) : words.theme.surface }
                    contentItem: RowLayout {
                        id: speakFace
                        spacing: 12
                        Icon { Layout.leftMargin: 18; Layout.preferredWidth: 24; Layout.preferredHeight: 24; name: "mic"; color: words.theme.accent }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label { Layout.fillWidth: true; text: qsTr("Speak"); font.pixelSize: words.theme.body + 1; font.weight: Font.DemiBold; color: words.theme.fg; elide: Text.ElideRight }
                            Label { Layout.fillWidth: true; text: qsTr("Practice your pronunciation, or have a conversation"); font.pixelSize: words.theme.small; color: words.theme.muted; wrapMode: Text.Wrap }
                        }
                        Icon { Layout.rightMargin: 14; Layout.preferredWidth: 20; Layout.preferredHeight: 20; name: "chevronRight"; color: words.theme.muted }
                    }
                }

                // ---- The choices (the same as the desktop's Practice page), in sections: each knows its place from
                // the order kept; one held by its title and dragged takes the place its middle is over.
                Item {
                    id: sectionBoard
                    objectName: "practiceSections"
                    Layout.fillWidth: true
                    implicitHeight: whatSection.height + cardsSection.height + advancedSection.height + 24
                    property var sectionIds: words.sectionOrder()
                    property bool settled: false
                    Component.onCompleted: Qt.callLater(function() { sectionBoard.settled = true })
                    Connections {
                        target: words.app
                        function onOptionsChanged() {
                            const kept = words.sectionOrder()
                            if (kept.join() !== sectionBoard.sectionIds.join()) sectionBoard.sectionIds = kept
                        }
                    }
                    function itemOf(sid) { return sid === "what" ? whatSection : sid === "cards" ? cardsSection : advancedSection }
                    function yOf(sid) {
                        let y = 0
                        for (let i = 0; i < sectionIds.length; ++i) {
                            if (sectionIds[i] === sid) return y
                            y += itemOf(sectionIds[i]).height + 12
                        }
                        return y
                    }
                    // The section being dragged, the finger at `middle`: before every other one whose own middle (as
                    // they stack without it) is below the finger.
                    function dragged(sid, middle) {
                        const others = sectionIds.filter((s) => s !== sid)
                        let at = 0, y = 0
                        for (let i = 0; i < others.length; ++i) {
                            const h = itemOf(others[i]).height
                            if (y + h / 2 < middle) at = i + 1
                            y += h + 12
                        }
                        const next = others.slice(0, at).concat([sid], others.slice(at))
                        if (next.join() !== sectionIds.join()) sectionIds = next
                    }
                FoldSection {
                    id: whatSection
                    sid: "what"
                    board: sectionBoard
                    title: qsTr("WHAT TO PRACTICE")
                    summary: fromBook.currentText
                    FieldName { text: qsTr("Words From") }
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
                    // (Include Passages isn't offered any more: saved passages are always practised, the owner's choice,
                    // 2026-12-16.)
                    SwitchRow {
                        name: "practiceStarred"
                        text: qsTr("Starred Words Only")
                        hint: qsTr("Only the words you marked with a star in the Word List.")
                        checked: words.app.options.practiceStarredOnly === true
                        onToggled: (on) => words.app.setOption("practiceStarredOnly", on)
                    }
                }
                FoldSection {
                    id: cardsSection
                    sid: "cards"
                    board: sectionBoard
                    title: qsTr("CARDS")
                    readonly property string mine: words.app.alongsideText.title || ""
                    // The words' language by name ("Spanish"); "Book Language" while there are no words yet.
                    readonly property string theirs: (words.p.languageName || "").length > 0 ? words.p.languageName : qsTr("Book Language")
                    readonly property bool mineFirst: (words.app.options.practiceDirections || [])[0] === "recall"
                    summary: (mineFirst ? mine : theirs) + " · " + (words.app.options.practiceTyped === true ? qsTr("Type It") : qsTr("Turn the Card"))
                    // Which side shows first: one choice (the owner's request, 2026-12-16: "a single box toggle like
                    // 'spanish or english first?'"; three check boxes before, with Definition → Word, taken out the same
                    // day; Sentence With a Gap went on 2026-12-10).
                    Label { text: qsTr("Show First"); color: words.theme.fg; font.pixelSize: words.theme.body }
                    Segments {
                        objectName: "practiceShowFirst"
                        labels: [cardsSection.theirs, cardsSection.mine]
                        names: ["dir-recognize", "dir-recall"]
                        current: cardsSection.mineFirst ? 1 : 0
                        onPicked: (index) => words.app.setOption("practiceDirections", [index === 1 ? "recall" : "recognize"])
                    }
                    Label {
                        objectName: "practiceShowFirstHint"
                        Layout.fillWidth: true
                        Layout.topMargin: -6
                        text: cardsSection.mineFirst ? qsTr("You see the meaning in %1 and say the word in the book's language.").arg(cardsSection.mine)
                                                     : qsTr("You see the word as the book has it and say what it means in %1.").arg(cardsSection.mine)
                        wrapMode: Text.Wrap
                        color: words.theme.muted
                        font.pixelSize: words.theme.px(12)
                    }
                    // How: two short choices (the owner's request, 2026-12-10: "this menu is really confusing"; what joins
                    // the Word List is in Settings now).
                    Label { text: qsTr("Answer"); color: words.theme.fg; font.pixelSize: words.theme.body }
                    Segments {
                        objectName: "practiceAnswer"
                        labels: [qsTr("Turn the Card"), qsTr("Type It")]
                        names: ["answer-turn", "answer-type"]
                        current: words.app.options.practiceTyped === true ? 1 : 0
                        onPicked: (index) => words.app.setOption("practiceTyped", index === 1)
                    }
                    // Said plainly (the owner's report, 2026-12-16: "Card Front: The Word Alone" was confusing).
                    FieldName { text: qsTr("Front of the Card") }
                    ComboBox {
                        objectName: "practiceFront"
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "key"
                        model: [{"key": false, "label": qsTr("Just the Word")}, {"key": true, "label": qsTr("The Word in Its Sentence")}]
                        currentIndex: words.app.options.practiceSentenceFront === true ? 1 : 0
                        onActivated: words.app.setOption("practiceSentenceFront", currentValue)
                    }
                    Label {
                        objectName: "practiceFrontHint"
                        Layout.fillWidth: true
                        Layout.topMargin: -6
                        text: qsTr("What the card shows before you turn it over.")
                        wrapMode: Text.Wrap
                        color: words.theme.muted
                        font.pixelSize: words.theme.px(12)
                    }
                    // The order the cards come in.
                    FieldName { text: qsTr("Order") }
                    ComboBox {
                        id: order
                        objectName: "practiceOrder"
                        Layout.fillWidth: true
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
                    // Read aloud on the cards (the owner's request, 2026-12-16); the card's own settings button has the
                    // same switch, with the voice.
                    SwitchRow {
                        name: "practiceReadCards"
                        text: qsTr("Read Words Aloud on the Cards")
                        hint: qsTr("The word in the book's language, as a card shows it.")
                        checked: words.app.options.readCardsAloud === true
                        onToggled: (on) => words.app.setOption("readCardsAloud", on)
                    }
                }
                // Advanced, folded at first (the owner's request, 2026-12-16: "this can be moved to an advanced menu which
                // is collapsed by default"): the card turning over and the next card coming, as the page turns are set (as
                // on the desktop), and the cards' text.
                FoldSection {
                    id: advancedSection
                    sid: "advanced"
                    board: sectionBoard
                    title: qsTr("ADVANCED")
                    summary: qsTr("Animations, the card's font and size")
                Label { text: qsTr("Animations"); color: words.theme.fg; font.weight: Font.DemiBold }
                FieldName { text: qsTr("Turning a Card") }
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
                Label { text: qsTr("Card Text"); color: words.theme.fg; font.weight: Font.DemiBold; Layout.topMargin: 6 }
                FieldName { text: qsTr("Font") }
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
                    // The direction and, under it, how far the session is: two short lines (the owner's report and choice,
                    // 2026-12-20: on one line beside the four buttons, "Spanish → English" ran into "6 of 633" on a
                    // phone's width). Each is cut with … before it would leave its place.
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            objectName: "cardDirection"
                            Layout.fillWidth: true
                            text: words.p.direction || ""
                            elide: Text.ElideRight
                            color: words.theme.muted
                            font.pixelSize: words.theme.small
                        }
                        Label {
                            objectName: "cardProgress"
                            Layout.fillWidth: true
                            text: words.p.progress || ""
                            elide: Text.ElideRight
                            color: words.theme.muted
                            font.pixelSize: words.theme.small
                        }
                    }
                    // Hear the card's word (the owner's request, 2026-12-15: "add text so speech").
                    IconButton {
                        objectName: "cardHear"
                        theme: words.theme
                        iconName: "speaker"
                        text: qsTr("Hear Pronunciation")
                        onClicked: words.app.hearWord(words.p.wordId || 0)
                    }
                    // The read-aloud settings, as in the translation sheet (the owner's request, 2026-12-16: "make it the
                    // same UI settings as while reading for the voice stuff"): the speed, the volume, the voice, and Read
                    // Words Aloud on the Cards. Opened from the session's menu, the one menu here (the owner's request,
                    // 2026-12-20: "it's a bit weird ... to have the speech settings with the 2 horizontal bars as well as
                    // the 3 vertical dots. We have 2 different settings menu. I think we should just have one").
                    Dialog {
                        id: cardVoiceDialog
                        objectName: "cardVoiceDialog"
                        parent: Overlay.overlay
                        anchors.centerIn: parent
                        width: Math.min(words.width - 32, 420)
                        modal: true
                        title: qsTr("Read Aloud Settings")
                        standardButtons: Dialog.Close
                        VoiceSettings {
                            objectName: "cardVoiceSettings"
                            width: parent.width
                            app: words.app
                            theme: words.theme
                            open: cardVoiceDialog.visible
                            language: words.p.language || ""
                            prefix: "cardVoice"
                            autoKey: "readCardsAloud"
                            autoText: qsTr("Read Words Aloud on the Cards")
                            autoName: "cardReadAloud"
                        }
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
                                objectName: "cardVoiceOptions"
                                text: qsTr("Read Aloud Settings…")
                                onTriggered: cardVoiceDialog.open()
                            }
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
                            font.pixelSize: Math.round(words.theme.px(words.p.frontIsLong ? 19 : 30) * card.scale)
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
                            font.pixelSize: Math.round(words.theme.px(22) * card.scale)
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
                            font.pixelSize: Math.round(words.theme.px(12) * card.scale)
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
        Item {
            clip: true   // the search scrolls away under the tabs, not over them and the status bar (2026-12-21)
            // Search, book and order, and the lines under them: they scroll away with the words (the owner's request,
            // 2026-12-20: "like half the screen is taken up by the search words and meaning, all books, and date added
            // options. That should move out of the way when I scroll down ... it shouldn't be pinned to the top"). The
            // list fills the page; its header is an empty space as tall as this block, and the block follows that
            // space as the list moves (in front of the list, so it takes its own touches). A tap on Word List while it
            // shows brings the list, and with it the search, back to the top. One drop-down a row: "Recently Looked
            // Up" fits a phone's width.
            Rectangle {
                id: filterBlock
                objectName: "wordFilters"
                width: parent.width
                height: filters.implicitHeight + 24
                y: list.originY - list.contentY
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
                            font.pixelSize: words.theme.px(13)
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
                            {"box": "recent", "up": "recent-oldest", "down": "recent", "label": qsTr("Date Looked Up")},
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
                        font.pixelSize: words.theme.px(13)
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
                            font.pixelSize: words.theme.px(13)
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
                // Add Missing Highlights (the owner's choice, 2026-12-18; as on the desktop): the highlighted words
                // that never joined the Word List, listed and asked first; then the run's result, with Undo.
                RowLayout {
                    id: missingRow
                    objectName: "missingHighlightsRow"
                    Layout.fillWidth: true
                    // Counted a moment after the Word List shows, and again when the words change while it shows: never
                    // as the Words screen opens (the count is slow on a phone; the owner's report of lag, 2026-12-20).
                    Timer {
                        id: missingCountTimer
                        interval: 500
                        running: words.tab === 1 && words.visible
                        onTriggered: words.app.countMissingHighlights()
                    }
                    Connections {
                        target: words.app
                        function onWordsChanged() { if (words.tab === 1 && words.visible) missingCountTimer.restart() }
                    }
                    readonly property var m: words.app ? words.app.missingHighlights : ({})
                    readonly property int count: m.count || 0
                    visible: count > 0 || (m.result || "") !== ""
                    Label {
                        objectName: "missingHighlightsStatus"
                        Layout.fillWidth: true
                        text: missingRow.count > 0
                              ? (missingRow.count === 1 ? qsTr("1 word highlighted but not in the Word List")
                                                        : qsTr("%1 words highlighted but not in the Word List").arg(missingRow.count))
                              : (missingRow.m.result || "")
                        wrapMode: Text.Wrap
                        font.pixelSize: words.theme.px(13)
                        color: words.theme.muted
                    }
                    Button {
                        objectName: "missingHighlightsAdd"
                        flat: true
                        visible: missingRow.count > 0 || missingRow.m.canUndo === true
                        text: missingRow.count > 0 ? qsTr("Add Them…") : qsTr("Undo")
                        onClicked: {
                            if (missingRow.count > 0) {
                                missingAsk.items = words.app.missingHighlightList()
                                missingAsk.open()
                            } else {
                                words.app.undoAddedHighlights()
                            }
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
                    readonly property string limit: c.limit || ""
                    Label {
                        objectName: "contextStatus"
                        Layout.fillWidth: true
                        // The daily limit reached: said plainly, in a warning box (the owner's choice, 2026-12-18).
                        textFormat: contextRow.limit !== "" ? Text.StyledText : Text.PlainText
                        padding: contextRow.limit !== "" ? 8 : 0
                        background: Rectangle {
                            visible: contextRow.limit !== ""
                            color: "transparent"
                            border.color: "#C98A2E"
                            radius: 6
                        }
                        text: contextRow.limit !== ""
                              ? "<b>⚠ " + qsTr("Daily Limit Reached") + "</b><br>"
                                + contextRow.limit.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
                              : contextRow.c.stopping === true ? (contextRow.c.status || "")
                              : contextRow.running ? (contextRow.c.automatic === true
                                                    ? qsTr("Defining new words in context: %1 of %2").arg(contextRow.c.done || 0).arg(contextRow.c.total || 0)
                                                    : qsTr("Defining in context: %1 of %2 words").arg(contextRow.c.done || 0).arg(contextRow.c.total || 0))
                                                 : (contextRow.c.status || "")
                        visible: text !== ""
                        wrapMode: Text.Wrap
                        font.pixelSize: words.theme.px(13)
                        color: contextRow.limit !== "" ? words.theme.fg : words.theme.muted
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
            Rectangle { width: parent.width; height: 1; y: filterBlock.y + filterBlock.height; z: 2; color: words.theme.line }
        ListView {
            id: list
            objectName: "wordList"
            anchors.fill: parent
            clip: true
            // The room the search, book and order take at the top of the words (they lie over it: above).
            header: Item {
                width: list.width
                height: filterBlock.height + 1
            }
            // A header that grows does so upwards: a list at its top goes along (as in the library).
            property bool atTop: true
            onContentYChanged: atTop = contentY <= originY + 1
            onOriginYChanged: if (atTop && !moving) Qt.callLater(list.positionViewAtBeginning)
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
                            font.pixelSize: words.theme.px(13)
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
                            // The count and a drawn arrow (the phone's fonts lack ▾ and ▴: the owner's report, 2026-12-20:
                            // "an icon is not displaying next to where it says +1").
                            Row {
                                id: chipText
                                anchors.centerIn: parent
                                spacing: 3
                                Label {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "+" + entry.modelData.alternatives.length
                                    font.pixelSize: words.theme.px(13)
                                    color: words.theme.muted
                                }
                                Icon {
                                    objectName: "meaningsArrow"
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 14
                                    height: 14
                                    name: entry.open ? "chevronUp" : "chevronDown"
                                    color: words.theme.muted
                                }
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
                                font.pixelSize: words.theme.px(12)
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
                                objectName: "wordPlaceLine"
                                // The book, the page, and the day it was last looked up (the owner's request, 2026-12-16).
                                text: [entry.modelData.book,
                                       entry.modelData.page ? qsTr("p. %1").arg(entry.modelData.page) : "",
                                       entry.modelData.lookedUp ? qsTr("Looked Up %1").arg(entry.modelData.lookedUp) : ""].filter((s) => s.length > 0).join(" · ")
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                font.pixelSize: words.theme.px(12)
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
                                Row {
                                    id: placesChip
                                    anchors.centerIn: parent
                                    spacing: 3
                                    Label {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "+" + entry.modelData.otherPlaces
                                        font.pixelSize: words.theme.px(13)
                                        color: words.theme.muted
                                    }
                                    Icon {
                                        objectName: "placesArrow"
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 14
                                        height: 14
                                        name: entry.placesOpen ? "chevronUp" : "chevronDown"
                                        color: words.theme.muted
                                    }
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
                                            font.pixelSize: words.theme.px(13)
                                            color: otherPlace.modelData.here ? words.theme.fg : words.theme.muted
                                            elide: Text.ElideRight
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            leftPadding: 10
                                            visible: text !== ""
                                            text: otherPlace.modelData.here ? otherPlace.modelData.sentence : qsTr("This book isn't in the library on this device.")
                                            font.pixelSize: words.theme.px(12)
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
                                font.pixelSize: words.theme.px(12)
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
                objectName: "noWords"
                // Of the list itself, in the room under the search, book and order. (Inside its content it was as high as
                // the header and lay hidden behind them.)
                parent: list
                x: 24
                y: filterBlock.height + Math.max(8, (list.height - filterBlock.height - height) / 2)
                width: list.width - 48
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
                    font.pixelSize: words.theme.px(13)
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
