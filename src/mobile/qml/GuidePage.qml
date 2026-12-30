// Getting Started: how the phone app works, section by section (the desktop's guide, for fingers instead of a mouse).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import FreeReaderMobile

Page {
    id: guide
    property MobileApp app
    property Theme theme
    signal closeRequested()

    background: Rectangle { color: guide.theme.bg }
    header: Rectangle {
        height: 56
        color: guide.theme.surface
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 4
            BarButton { text: qsTr("‹ Back"); theme: guide.theme; onClicked: guide.closeRequested() }
            Label { text: qsTr("Getting Started"); font.pixelSize: guide.theme.title; font.weight: Font.DemiBold; color: guide.theme.fg; Layout.fillWidth: true }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: guide.theme.line }
    }

    // {title, lines}: each section of the guide.
    readonly property var sections: [
        { title: qsTr("Your Books"), lines: [
            qsTr("Tap + (Add Book) and choose a book on this phone: EPUB, Kindle (MOBI, AZW3), FB2, comics (CBZ), text and more. Books with DRM can't be opened."),
            qsTr("Tap a book to read it; press and hold it for its menu: Collections, Details, Edit Details, Mark as Finished, Mark as Unread, Remove from Library."),
            qsTr("Details: the book's cover, language and description, and how far you've read. For a book in Spanish, also whether it is Spain's Spanish or Latin America's, and the words that show it."),
            qsTr("Above the books: the filter (Reading, Finished, a language, a collection) and the order, on one line. The magnifying glass at the top searches titles and authors; the ⋮ menu has Search All Books, Go to Latest Bookmark and Show List."),
            qsTr("Collections: + New Collection is at the end of the filter. Choose one there to see its books, and Add Books From Library (in the ⋮ menu, or press and hold the collection) to add many at once."),
            qsTr("Continue Reading opens the book you read last where you left it."),
            qsTr("Audiobooks, in the library: + (Add Audiobook) takes a folder on this phone with an audiobook, or with a folder for each. The sound goes on when you leave its page or turn the screen off; the bar at the bottom pauses it. Speed, Sleep Timer and the chapters are on its page.") ] },
        { title: qsTr("Reading"), lines: [
            qsTr("Swipe left or right to turn the page. A tap never turns it: a tap on a word selects it, and a tap beside the words or on the page line at the bottom opens the menu (a tap on a link follows it; on a picture, shows it full screen)."),
            qsTr("The menu: Contents and Notebook, Search, Bookmark This Page, and Aa for the text and layout. At the bottom: the chapter, the beginning of the book, the previous and next chapter, Go To (a page or a percent), My Place, and the other language beside the text."),
            qsTr("After a jump (contents, a search result, a link) the chip Back to Page… takes you back."),
            qsTr("My Place (at the bottom of the menu) makes the page shown the place the book opens at, on your other devices too, also when you have read further; moving the place back is asked first."),
            qsTr("Aa: the text size, line spacing, margins and font, the page width and two pages side by side on a wide screen, the page-turn animation and the theme, for all books, the book's language or this book only.") ] },
        { title: qsTr("Words and Sentences"), lines: [
            qsTr("Press and hold a word to select it; keep holding and drag to take in more words. Lift your finger to see what to do with them, right above the words."),
            qsTr("The translation sheet and the Dictionary card: drag the top strip to any height (it's kept), flick it down to close it, and double-tap it to fit the answer again. The arrow at its right, or a flick up, makes this sheet full height; at full height the arrow closes it."),
            qsTr("Dictionary: the word's card from the offline dictionaries (Flip for the other language). Translate: the meaning in this sentence. Explain: the whole sentence, with notes on its grammar and idioms."),
            qsTr("Listen reads the words aloud; the speaker on a card says the word."),
            qsTr("Highlight in a color, add a note, or bookmark the word. Everything is in the Notebook (Contents and Notebook > Notebook)."),
            qsTr("Removing a highlight takes that place out of the Word List too; Undo brings both back.") ] },
        { title: qsTr("Translation"), lines: [
            qsTr("A single word starts with the offline dictionary's entry. The buttons at the bottom ask another engine."),
            qsTr("Gemini (Google, online) answers in context; add a free key in Settings. The offline dictionaries work without the internet. Your Word List is asked last."),
            qsTr("At Gemini's daily limit (the free plan's), a lookup that would ask Gemini asks first: Ask Gemini Anyway, or go on with the next engine. The question says when the limit renews."),
            qsTr("In Settings: use Gemini only for Explain This Sentence, how long to wait for it, and Keep This Book Offline."),
            qsTr("Show %1 Alongside (the menu's bottom bar) is a work in progress for now: the button says so. It will show each paragraph of the page in your language, under the page or beside it on a tablet.").arg(guide.app.alongsideText.title || "") ] },
        { title: qsTr("Practice"), lines: [
            qsTr("Every word you translate or highlight joins the Word List. Practice shows them as flashcards, with the same schedule as the desktop. In the library, the Practice button opens Flashcards, the Word List or Translate; while reading, the menu's Practice opens them under the book."),
            qsTr("Speak, in Practice: say a sentence from your Word List and see which words weren't clear and how to say them, or have a live conversation about what you are reading: tap the microphone and talk as on the phone. Gemini listens (it needs your Gemini key)."),
            qsTr("On a card: tap it to turn it over and back; tap left of it for the card before, right of it for the next, or swipe it. The ⋮ beside the star: Practice Menu, Restart, End Session."),
            qsTr("Under the book, drag the bar at the top of the cards for more cards or more page; drag or flick it all the way up for the whole screen. While Practice, the Word List or Translate is open there, a swipe doesn't turn the book's page."),
            qsTr("The lock in the practice panel's header keeps the page from turning; tap it to let the page turn, and again to lock it."),
            qsTr("Newest First starts with the word you highlighted or looked up last, also one in the Word List for long; Oldest First the other way round."),
            qsTr("Highlighted words that never joined the Word List (Add Highlighted Words to the Word List was off) are counted in the Word List: Add Them… lists them by book to tick, and Undo takes them away again."),
            qsTr("On the start screen, choose which words (from a book, starred), which language shows first, whether to type the answer, and the order. A section folds when its title is tapped; hold a title and drag to move it. A card's word is read aloud by itself: the button beside the card's speaker has the voice and the switch."),
            qsTr("Tap a word in the Word List for Word Details (its meanings and every sentence it was read in), Show in Book or Change Meaning."),
            qsTr("Hold a word in the Word List to select words, then Practice only them (two or more) or Add to Deck; decks are chosen in Words From."),
            qsTr("Redefine in Context (in the Word List) asks Gemini Flash what each word means in every sentence it was read in, and adds the new meanings."),
            qsTr("New words are defined that way by themselves a few seconds after they join (Settings: Define New Words in Context). Remove Unused Meanings, in the same place, takes away the meanings none of a word's sentences uses; Undo Last Run puts them back.") ] },
        { title: qsTr("Your Notes"), lines: [
            qsTr("Notebook > Export… shares the Notebook (to email, Drive, Keep…) or saves it as Markdown, text, CSV, TSV or JSON."),
            qsTr("Notebook > Import Highlights… brings in a Kindle export (Bookcision's JSON or My Clippings.txt) or a Biblioglot Notebook export. What would come in is shown first."),
            qsTr("Statistics (the library's menu) shows your reading time, days in a row, new words and reviews.") ] },
        { title: qsTr("Privacy"), lines: [
            qsTr("Your books, notes and words stay on this phone. Only the words you translate with Gemini are sent to Google, with your key."),
            qsTr("Report a problem with an AI answer with Report on its card.") ] }
    ]

    Flickable {
        id: guideFlick
        objectName: "guideFlick"
        anchors.fill: parent
        contentWidth: width
        contentHeight: body.implicitHeight + 40
        flickableDirection: Flickable.VerticalFlick
        clip: true
        ColumnLayout {
            id: body
            x: 20
            y: 12
            width: guideFlick.width - 40
            spacing: 6
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: guide.theme.body
                color: guide.theme.fg
                text: qsTr("Biblioglot is an e-book reader built for reading in another language: press and hold a word and its meaning in this sentence is a tap away; the words you look up become flashcards.")
            }
            Repeater {
                model: guide.sections
                delegate: ColumnLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 6
                    Label {
                        Layout.topMargin: 14
                        text: modelData.title.toUpperCase()
                        font.pixelSize: guide.theme.px(12)
                        font.weight: Font.DemiBold
                        font.letterSpacing: 1
                        color: guide.theme.muted
                    }
                    Repeater {
                        model: modelData.lines
                        delegate: Label {
                            required property string modelData
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: "• " + modelData
                            font.pixelSize: guide.theme.body
                            color: guide.theme.fg
                        }
                    }
                }
            }
        }
    }
}
