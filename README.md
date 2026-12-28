# Biblioglot

**Read books in another language: tap or right-click a word and its meaning is right there.** Every word you
highlight becomes a flashcard, and your place, highlights and words follow you between your computer and your phone.

**[Download for Windows](https://github.com/cincottash/Biblioglot/releases/latest/download/Biblioglot.exe)** ·
[Linux AppImage (experimental)](https://github.com/cincottash/Biblioglot/releases/latest/download/Biblioglot-x86_64.AppImage) ·
Android: in testing on Google Play ·
[Website](https://cincottash.github.io/Biblioglot/)

![Don Quijote with a word's dictionary card open: its meanings, Highlight, Translate With and Flip to Spanish](.github/screenshot.png)

## A quick look

![A page of Don Quijote turning with the Page Curl animation](.github/readme/page-curl.gif)

<table>
<tr>
<td width="50%"><img src=".github/readme/practice-workspace.png" alt="Flashcards beside the book, with the page's highlights"><br><b>Practice beside the book:</b> flashcards, the Word List, Translate and Speak next to the page.</td>
<td width="50%"><img src=".github/readme/settings-sync.png" alt="Settings, Sync: signed in with Google, Sync Automatically on"><br><b>Sync with your Google Drive:</b> places, highlights, notes, words, flashcards and books on every device.</td>
</tr>
<tr>
<td><img src=".github/readme/notebook.png" alt="Highlights on the page and the Notebook beside it"><br><b>Highlights, notes and bookmarks</b> in four colors, all in the Notebook.</td>
<td><img src=".github/readme/statistics.png" alt="Statistics as cards: time read, days in a row, pages, a calendar of the year, days of the week, time of day, reading speed"><br><b>Statistics as cards:</b> drag them into any order, choose how each is shown, open one for more.</td>
</tr>
<tr>
<td><img src=".github/readme/pdf.png" alt="A PDF of the Spanish Constitution read as flowing text"><br><b>PDFs read like e-books:</b> the text flows to the window, so every word can be translated.</td>
<td><img src=".github/readme/translation-order.png" alt="Settings, Translation Order: Gemini, LM Studio, the offline dictionaries, the offline translator"><br><b>Your choice of engines, in your order:</b> Gemini, LM Studio, offline dictionaries and translator.</td>
</tr>
</table>

**On your phone (Android):**

<table>
<tr>
<td width="25%"><img src=".github/readme/phone-translate.png" alt="The phone: a word's meaning in the translation sheet"><br><b>Tap a word</b> for its meaning.</td>
<td width="25%"><img src=".github/readme/phone-menu.png" alt="The phone: highlights on the page and the reading menu"><br><b>Highlights</b> and the menu.</td>
<td width="25%"><img src=".github/readme/phone-notebook.png" alt="The phone: the Notebook with a bookmark and highlights"><br><b>The Notebook.</b></td>
<td width="25%"><img src=".github/readme/phone-practice.png" alt="The phone: a flashcard"><br><b>Flashcards.</b></td>
</tr>
</table>

| System | File | Status |
| --- | --- | --- |
| Windows 10 and 11 | [`Biblioglot.exe`](https://github.com/cincottash/Biblioglot/releases/latest/download/Biblioglot.exe) (one file, nothing to install) | Tested |
| Linux | [`Biblioglot-x86_64.AppImage`](https://github.com/cincottash/Biblioglot/releases/latest/download/Biblioglot-x86_64.AppImage) | Experimental |
| Android | Google Play | In closed testing |

Every version is on the [Releases](https://github.com/cincottash/Biblioglot/releases) page. Biblioglot was
called FreeReader until version 0.7.18; your library, settings and keys carry over.

---

## Getting started

1. **Start `Biblioglot.exe`.** The first start asks for your language (English or Spanish) and the languages you
   read; **Download and Start** gets their dictionaries and the offline translator.
2. **Add Books** (or drop files on the window) and open one. EPUB, PDF, Kindle, comics and more: see
   [Book formats](#book-formats) below.
3. **Right-click a word and choose Translate** (on the phone: tap it). Highlight the words you want to keep; they
   become flashcards.

Two optional extras: a free **Gemini key** (Settings ▸ Translation) for translations that fit the sentence, and
**Settings ▸ Sync** to read on your phone too. **Help ▸ Getting Started** (Shift+F1) has a guide inside the app.

Each section below has a short summary; click **More…** under it for the details.

## Translate

- **A word:** right-click it ▸ **Translate** (Ctrl+E). A dictionary card opens with its meaning in that sentence
  first; **Flip to Spanish** turns it over to the Spanish definitions.
- **A sentence:** right-click ▸ **Explain This Sentence** (Ctrl+Shift+E): its meaning and how it works.
- **A whole page:** **View ▸ Show English Alongside** (Ctrl+Shift+B) puts your language beside every paragraph.
- **Online or offline:** Google's Gemini (free tier), LM Studio on your computer, or the downloaded dictionaries and
  translator with no internet, in the order you choose (**Settings ▸ Translation ▸ Translation Order**).

<details>
<summary>More about translation</summary>

- **Right-click** a word (it's selected for you) or a selection and choose **Translate** (or select and press
  Ctrl+E). A word opens as a dictionary card, all in English but the word itself: each part of speech with its
  meanings, the one in that sentence first, and its dictionary form ("tenía": a form of tener). **Flip to Spanish**
  turns it over to the Spanish definitions. A passage shows its translation, with **Copy**. **Hear Pronunciation**
  and **Highlight** are at the top right: Highlight highlights the word in the color you used last without another
  right-click (again: Remove Highlight, which also takes that place out of the Word List; the word itself goes with
  its last place, and **Undo** brings both back). The same menu has Dictionary, Copy, Search the Web and Search
  Wikipedia; Translate is always first. The whole sentence translated is **Explain This Sentence**'s job (below).
- **Translate With**, under an answer, has a button for each engine that can answer (**Dictionary**, **Gemini**, **LM
  Studio**, **Offline**): click one for its answer, and another to go back.
- **Dictionary** (right-click a word) opens the word's whole entry, laid out like a printed dictionary: its forms
  and origin, each part of speech, numbered senses with their labels (colloquial, Mexico…) and examples. A verb
  form opens its verb ("dijo" → decir). **Full Definition** opens the entry on Wiktionary; **Translate** switches to
  the translation pop-up. Spanish books use the Spanish definitions download below; English books, the English
  one.
- **The card turns over** like a flashcard: one side all in the book's language (the definitions), the other all in
  English (the meanings). **Flip to English** / **Flip to Spanish** at its bottom right turns it. The sides come from
  Gemini or LM Studio when they answer, else from the offline dictionaries (the Spanish definitions and the
  Spanish–English entry). Flip is always there: a side with nothing on it says why, and offers the download.

  ![The Dictionary card's Spanish side](.github/readme/dictionary-flip.png)

  ![The Dictionary card for "ingenioso"](.github/readme/dictionary.png)
- **Explain This Sentence** (right-click, or Ctrl+Shift+E): the sentence in your language with short notes on how
  it works (verb forms, pronouns, idioms, old words).
- **Any size you like:** drag the translation pop-up's, the Dictionary card's or a footnote's edges or corner (the
  grip at its bottom right) to make it bigger or smaller. It keeps that width, and takes at most that height (a short
  answer stays small, a long one scrolls); double-click the grip for the automatic size again. On the phone, drag the
  top edge of the translation sheet or the Dictionary card.
- **Show English Alongside** (View menu, Ctrl+Shift+B; for a Spanish speaker, Spanish) is a work in progress for
  now: the command is there and says so. It will show your language for every paragraph on the page in a panel
  beside it, a page at a time.
- Prefer the pop-up as soon as you select? Turn on **Tools ▸ Translation ▸ Translate When Text Is Selected**.
- **The order of the engines:** a single word starts with the offline dictionary's entry, when it has the word.
  Everything else is answered by one engine at a time, in the order of **Settings ▸ Translation ▸ Translation Order**
  (on the phone, **Settings › Translation Order**): at first **Google's Gemini** (free tier, no card needed), then
  **LM Studio** on your own computer (optional), then the **offline dictionaries** and the **offline translator**.
  **Move Up** and **Move Down** change it. Last of all comes what your **Word List** already says (a meaning saved for
  another sentence may not fit this one). The next one is asked only when the one before can't answer or
  is switched off (**Settings ▸ Translation**), or when Gemini or LM Studio takes longer than its **Wait** time there
  over a word or passage (2.5 seconds at first): its late answer doesn't replace the one showing, and is kept for
  next time.
- When Gemini's free limit for the day is used up, a lookup that would ask Gemini asks you first: **Ask Gemini
  Anyway**, or go on with the next engine (**Use the Offline Dictionary**, say). The question says when the limit
  renews. A word Gemini answered before shows its kept answer without asking.
- Every Gemini and LM Studio answer is kept, so looking up the same words again costs nothing and works offline; a
  kept answer follows the same order (Gemini's is used while Gemini is on).
- The offline dictionaries look past an article and a plural: "el mango" finds **mango**, "las lanzas" finds **lanza**
  (unless the dictionary has the whole phrase, as with "La Mancha").
- **Stop, Retry, Go Back:** while Gemini is being asked, **Stop** (or Esc) ends the question; an answer that was there
  before comes back. When Gemini doesn't answer in time, the box says so and offers
  **Retry** and **Go Back**.
- **Gemini for explanations only:** turn on **Tools ▸ Translation ▸ Use Gemini Only for Explain This Sentence**
  and Gemini answers only **Explain This Sentence**. Words, passages and the paragraphs alongside then come from
  the offline dictionaries and the offline translator (or LM Studio, when it's on and running).
- **Set up Gemini once:** get a free key at [aistudio.google.com/apikey](https://aistudio.google.com/apikey), then
  paste it in **Settings ▸ Translation…**. The key is kept in Windows Credential Manager
  (or the system's key store on Linux), never in a file. **Test** looks up one word to check it works.
- **Keeping text offline:** Gemini is the only engine that sends text over the internet, so turning off **Use
  Gemini** keeps every book offline. **Keep This Book Offline** does it for the open book only. Both are in
  **Settings ▸ Translation**, and in the translation settings window, which also counts the books kept offline.
- **Your language: English or Spanish.** Biblioglot's menus, buttons and messages, its translations and its
  explanations are all in the language you choose, and so are its numbers ("30,6 MB" in Spanish, unless the
  computer itself is set to a Spanish-speaking country's own format). A Spanish speaker reads English books with
  Spanish meanings, the same way an English speaker reads Spanish ones.
- **Language packs:** the first start asks for your language and the languages you read. The app switches to your
  language at once, and every pack is ticked, so one click (**Download and Start**) gets everything. Nothing is
  downloaded before that click, so the app itself stays small. A pack holds a language's dictionary, its definitions
  and the offline translator. **Settings ▸ General…** changes them later (Download, Uninstall) and changes your
  language (**Restart Now** reopens the window in it). Only languages with every part are offered, in both
  directions: English and Spanish, so far.

  ![The welcome in Spanish: your language, and the language packs ticked](.github/readme/welcome-es.png)
- **Offline dictionaries** (in the language packs, or one by one in the translation settings) answer single words
  with no internet, when the engines before them can't:
  - **Spanish → English** (31 MB): 120,000 words from [Wiktionary](https://en.wiktionary.org) (CC BY-SA 4.0),
    with verb forms ("tenía" → tener). [Release](https://github.com/cincottash/Biblioglot/releases/tag/dictionary-es-en-1).
  - **English definitions** (11 MB), for English books: 160,000 words and names from
    [Open English WordNet](https://github.com/globalwordnet/english-wordnet) (CC BY 4.0), with their forms
    ("ran" → run, "studies" → study). [Release](https://github.com/cincottash/Biblioglot/releases/tag/dictionary-en-1).
  - **Spanish definitions** (46 MB), for the Dictionary card: 148,000 Spanish words defined in Spanish, from the
    [Spanish Wiktionary](https://es.wiktionary.org) (CC BY-SA 4.0). [Release](https://github.com/cincottash/Biblioglot/releases/tag/dictionary-es-es-1).
  - **English → Spanish** (6 MB), for Spanish speakers: 74,000 English words with their Spanish meanings and 84,000
    forms ("went" → go), from the English Wiktionary's translation tables and the Spanish Wiktionary's English
    entries (CC BY-SA 4.0), common words first. [Release](https://github.com/cincottash/Biblioglot/releases/tag/dictionary-en-es-2).
- **Offline translator** (30 MB, optional download in the same place): translates sentences and pages with no
  internet, in a fraction of a second, when Gemini and LM Studio can't. It's
  [Bergamot](https://github.com/browsermt/bergamot-translator), the engine Firefox translates with, and Mozilla's
  models (MPL 2.0): Spanish → English comes with it, and English → Spanish (25 MB) with the English pack for Spanish
  speakers, or from **Translate** itself, which offers it when you translate that way. The phone has it too: the
  engine is part of the app, and **Settings › Translation › Offline Translator** (or **Translate**) downloads the
  model for each direction. Its translations are plainer than Gemini's and weaker on old Spanish, so they aren't
  kept: Gemini's answer replaces them once online. [Release](https://github.com/cincottash/Biblioglot/releases/tag/offline-translator-1),
  [English → Spanish model](https://github.com/cincottash/Biblioglot/releases/tag/translator-en-es-1).
- <img src=".github/readme/selection-menu.png" align="right" width="200" alt="The right-click menu of a selection, with Read Aloud">
  **Read Aloud** (right-click a selection, or the command list) reads the selected words in the book's language;
  **Stop Reading Aloud** in the same menu stops it.
- **A word you translate is read aloud** as its answer comes (up to four words; passages aren't), unless you turn
  off **Read Words Aloud When Translated**: in the translation's own settings (the button beside the speaker, with the
  speed and the volume) or in **Settings ▸ Audio…**.
- **Look up a word inside an entry:** in a dictionary card, right-click a word of the definition ▸ **Look Up** (a
  double-click selects a word, as on the page; on the phone, tap it) and the card shows that word's entry, with
  **‹ Back to …** to return. Handy for learning to read the Spanish definitions themselves.
- **Hear Pronunciation** and Read Aloud use the computer's own voices. **Settings ▸ Audio…** sets the speed, the
  volume and a voice for each language, with **Play Sample** to hear it. Windows: add a voice for the book's
  language (free) in Settings ▸ Time & Language ▸ Speech; the pop-up says when one is missing. Linux:
  speech-dispatcher with espeak-ng.

<br clear="right">

</details>

## Practice

- **Beside the book:** the **Practice** button (Ctrl+P) opens flashcards, the Word List and Translate next to the
  page.
- **Your words become cards:** every word you highlight or look up, practised in the directions you choose.
- **Speak:** say a sentence from your Word List and see which words weren't clear and how to say them, or have a
  conversation about what you are reading.
- **Word List:** every word with its meaning, book and page; export it to Anki.
- **Statistics** (Go menu): cards about your reading, books, words, practice and highlights, arranged your way.

<details>
<summary>More about practice</summary>

- **Practice while you read:** the **Practice** button in the reader's header (or Ctrl+P) opens a practice
  workspace beside the page, the way Kindle shows its notes beside the book. It has the flashcards, **Translate**
  (type or paste, and the translation appears as you type, with its own choice of engine) and the
  **Word List** of **This Page** (the words you looked up or highlighted on the pages showing), this book or all
  books, with their meanings. While it is open the page stays put: the lock left of **Search** at the top switches
  that, and so does **Lock the Page While Practicing** in **Settings ▸ Reading** (unlocked, the page turns with it
  open and new words show in it at once). Drag its edge by
  the page to make it wider; the button with the arrow at its top moves it to the page's other side (on the phone,
  above the book or on its left). **Maximize** at its top right spreads it over the page; the same button, now
  **Restore**, puts it back.
- **Practice Words** (at the top right of the library, or Ctrl+P there) turns the words you looked up or
  highlighted into flashcards (a highlighted word is never looked up for this: the offline dictionary fills in its
  meaning, or its card has a **Look Up Meaning** button). Each session goes through all your cards in the **Order**
  you choose: Random, Alphabetical, Newest First (the word highlighted or looked up last first), Oldest First, or
  Book Order. Click the card or the space above and
  below it (or press Space) to turn it, and again to turn it back; click left of the card for the card before, right
  of it for the next. **Next Card** (→) and **Previous Card** (←), beside **Show Answer**, do the same. On the phone,
  tap the card to turn it over and back; tap beside it, or swipe, for the card before or the next (a tap on the card
  itself never changes the card). Nothing is rated. The back lists the word's **Other Meanings**, and the word is
  highlighted in its sentence. A card whose text is too long for it shows it smaller until it all fits, instead of
  scrolling. The keys and taps are also in Help (on the phone: **How the Cards Work** in the card's ⋮ menu).
- **On the card:** the word in the book's language is read aloud by itself as its side of the card shows; the
  speaker reads it again, and the button beside it opens the same read-aloud settings as the translation box (speed,
  volume, voice) with **Read Words Aloud on the Cards** to turn it off. The star marks the word (Starred Words Only,
  the Word List). **Restart** starts the session again from its first card, with every card or the **Starred Cards
  Only**. On the phone, the ⋮ beside the star holds Practice Menu, Restart and End Session.
- **The practice page** has its choices in sections: **What to Practice**, **Cards** and **Advanced** (folded at
  first). Fold a section from its title, and drag the sections into any order (on the phone: hold a title, then drag).
- **Advanced ▸ Card Text:** the cards' font and text size. On the computer, drag a card's edges or corners
  to make it bigger (a double-click on them: the usual size again).
- **Advanced ▸ Animations:** the card turns over, and the next card comes in, with an animation you choose: the same
  styles as the page turns (Card Flip, Slide, Page Curl and more, or None), how long each takes, and their **Motion**.
- Your place is kept: go to the Word List, back to the book or the library, and Practice shows the same card again.
  **Practice Menu** goes back to the practice page with **Continue Practice**; on the phone, Back does the same.
- **Show First:** Spanish (you say the meaning) or English (you say the Spanish word). **Answer:** turn the card, or
  type it (missing accents are accepted but pointed out). **Front of the Card:** just the word, or the word in its sentence.
  Whether highlighted and looked-up words join the Word List is in **Settings ▸ Reading**.
- **Redefine in Context** (the Word List's button): every sentence each word was read in goes to Gemini Flash, which
  says what the word means in that sentence (a place saved without its sentence gets it from the book). A meaning a
  word doesn't have yet is added, so each word ends with its distinct meanings; the one shown becomes the meaning in its
  own sentence, unless you chose it, and each place keeps its sentence's translation. **Try 20 Words** shows the before
  and after without changing anything; a run copies the library first, can stop and go on later, and stops when Google's
  daily free limit is reached (a warning box says so, and when to start again), and **Undo Last Run** puts the words back. **Stop** waits for the questions
  already sent and saves each answer that comes back whole; a word whose answer didn't is asked next time.
  - New words are defined the same way by themselves, a few seconds after they join the Word List (**Define New Words
    in Context** in **Settings ▸ Translation**, on unless switched off; it needs a Gemini key).
  - **Remove Unused Meanings…** takes away the meanings a word had before that none of its sentences uses, once all
    its sentences were asked. The meaning shown stays, the words are listed first, and **Undo Last Run** puts them back.

  ![A flashcard with its answer shown](.github/readme/practice.png)
- **Speak** (a section of Practice; on the phone, **Speak** on the Practice page) needs a Gemini key and a microphone.
  Click the round button (or press Space), talk, and click it again; it stops by itself after 30 seconds.
  - **Repeat After Me** shows a sentence from your Word List (**Hear It** reads it aloud). Say it: the words that were
    hard to understand are marked, with how they sounded and what to change. **Hear Me** plays your recording. A
    foreign accent is fine; only what a native speaker would find hard to understand counts.
  - **Conversation** talks with you about the book you are reading. Each answer of yours is shown as it was heard,
    with one thing to fix, and the reply is read aloud; click it to see what it means.
  - Your recordings go to Google's Gemini with your own key, a small part of a cent each on a paid plan. Biblioglot
    doesn't keep them. Nothing of a book you keep offline is sent.
- **Word List:** every word with its meaning, book and page, in one list that scrolls on and on. Search, and
  **Export…** a file Anki can import.
  Double-click a word to see it in the book; right-click it for Go to Word, Change Meaning, Dictionary, Hear
  Pronunciation, decks, Star and Delete.
- **Word Details** (right-click a word ▸ **Word Details…**; on the phone, tap a word ▸ **Word Details**): everything
  about the word on one page. It shows the meaning shown and its other meanings, then every place you read it, book by
  book: the whole sentence with the word in bold, what it means there and the sentence's translation (once Redefine in
  Context has asked it), with **Go to This Place**. Below that: how often you looked it up, its decks, Star, Change
  Meaning, Copy, Start Over and Delete.
- **Sort** the words by when you looked them up or added them, the word, its meaning, book order, how often you
  looked them up or starred first; the arrow beside it turns the order the other way round (or click a column's
  heading, and again for the other way). The **Looked Up** column shows the day each word was last looked up, and
  **Times** how often. Drag a column's border to change its width.
- **A word's meanings:** a word with other meanings has a **+N ▾** button in its Meaning cell (on the phone, under
  its meaning) listing them all; pick one to show it instead. **Change Meaning…** (right-click, or double-click the
  meaning) lets you type your own or take one from your Word List, the offline dictionary, the offline translator,
  Gemini or LM Studio, each asked as it opens; click a list's name to fold it (it stays folded). A word with no
  meaning yet says **Find a Meaning…**, and **Find Missing Meanings** under the list looks up every such word at once.
  Words highlighted while **Add Highlighted Words to the Word List** was off are counted there too: **Add Them…**
  lists them by book, each ticked, and adds them dated by their highlight (a copy of the library first; **Undo**
  takes them away again).
- **Every place you met a word:** right-click it ▸ **Places** (on the phone: tap it ▸ **Places…**) lists every page
  you looked it up or highlighted it on, in every book, the latest first, with how many times and the sentence; pick
  one to go there. Its **Page** cell has a **+N ▾** button too, for the other places in every book (on the phone,
  after its book and page). Places travel with sync, so the phone's lookups are on the computer too.
- **Decks:** select words in the Word List (Ctrl+Click or Shift+Click; on the phone, hold a word), then **Decks ▾**
  (or right-click) ▸ **Practice Selected Words** to practise only them now, two or more (**Save as Deck…** on the
  practice page keeps them), or **Add Selected Words to Deck** to keep them in a deck with a name. Decks are listed in **Words
  From** and in the Word List's book box, where a deck of two or more words can be practised, lose words, be renamed or
  deleted (its words stay). Decks sync between your devices, with the words in them.
- **One word however you read it:** "los tobillos" and "tobillo" are one word, and so are a verb's forms, filed
  under the infinitive: "aflojaron", "aflojando" and "se aflojó" are all **aflojar**, "aterrorizada" is
  **aterrorizar**.
- **Statistics** (Go menu): 39 cards: time read, today, days in a row, pages, a calendar of the year, days of the
  week, time of day, reading speed and the time by book, language, device and author; books finished, being read
  and added; words, new words, lookups, the most looked up and the newest; flashcards gone through; highlights and
  their colors; answers by engine; your devices. Over the last 7, 30, 90 or 365 days or all time, for every book or
  one. Drag a card to move it (on the phone, hold it), show it as bars, a line, an area, a number, a table or a
  donut, make it wide or hide it (its menu, or Customize), and click it for a large chart and every figure. Lock the
  Cards keeps them in place.

</details>

## Highlights, notes and bookmarks

- **Highlight:** right-click a word or a selection and pick a color (pink, orange, yellow or blue); add a note to it.
- **Bookmark:** Ctrl+D for the page, or right-click a word ▸ **Bookmark Here**.
- **Notebook** (Ctrl+Shift+N): everything you marked in the book; export it, or import highlights from a Kindle.
- **Search** this book (Ctrl+F) or all your books (Ctrl+Shift+F).

<details>
<summary>More about highlights, notes, bookmarks and search</summary>

- **Highlight** in pink, orange, yellow or blue from the dots at the top of the right-click menu; the color you
  used last is the first dot. Highlights cover whole words; right-click one to change its color, add a note or
  remove it (its own color again removes it too). A selection made with the mouse blinks gently until it's
  highlighted or cleared, so it doesn't look like a highlight.
- **Bookmark This Page** (Ctrl+D, or the bookmark button), or **Bookmark Here** (right-click a word): a bookmark on
  that word, marked with a small ribbon. Going to it from the Notebook selects the word. When the book has other
  bookmarks, you're asked whether to remove the one before (or all of them), on the computer and the phone.
- **Go to Latest Bookmark** (Ctrl+Shift+D, or the bookmark-with-an-arrow button in the reader's and the library's
  header): the book with the bookmark you added last opens at its page, whichever book you're in.
- **Notebook** (Ctrl+Shift+N): the book's highlights, notes and bookmarks in reading order, filtered by kind or
  color. Click one to go there; **Export…** saves them as Markdown, plain text, CSV or TSV (for spreadsheets), or
  JSON (for other tools).
- **Recently Deleted** (File menu, the Notebook, Settings ▸ Sync): highlights, notes and bookmarks you deleted, on
  any device, with **Restore**.
- **File ▸ Import Highlights…** reads any of those exports back into a book, with their colors and notes, or brings
  highlights, notes and bookmarks from a Kindle (a Bookcision JSON export or a Kindle's My Clippings.txt) and can
  continue from your Kindle place. Each highlight is found by its text, so another edition of the book works too;
  words that edition says differently still go to the Word List, and passages and notes it doesn't have become
  bookmarks at about their place.
- **Search This Book** (Ctrl+F): every place a word or phrase appears, with its page. Accents and capitals don't
  matter unless you ask ("razon" finds "razón").
- **Search All Books** (Edit menu, Ctrl+Shift+F): the same in the text of every book in the library, book by
  book; click a result to open the book there. From the library it starts with what is typed in the title search.

Biblioglot never changes your book files: highlights and notes live in its own database.

</details>

## Sync and the phone

- **Settings ▸ Sync:** sign in with the same Google account on each device. Your places, highlights, notes,
  bookmarks, words, flashcards and books stay the same everywhere, in a hidden folder of your own Google Drive.
- **Pick up where you stopped:** open a book on the phone at the page you reached on the computer, and back.
- **The phone app (Android):** swipe to turn the page, tap a word for its meaning, pinch for the text size.

<details>
<summary>More about sync</summary>

**Settings ▸ Sync** (on the phone, **Settings › Sync**): sign in with the same Google account on each device, and
your places, highlights, notes, bookmarks, Word List, flashcards, reading statistics and settings stay the same
everywhere. They're kept in a hidden folder of your own Google Drive that only Biblioglot can see; your API keys
stay on each device.

- **Sync Automatically** syncs at the start, when a book opens or closes, every 5 minutes, 15 seconds after you
  stop reading (at once if you switch to another program first), when you come back after a while, and on closing.
- **Where you stopped:** a book opens at the furthest place read on any device, and that place never goes
  backwards: go back and reread or mark up an earlier chapter, and the book still opens where you got to (**Back
  to Page …** returns to the page you were rereading; **Mark as Unread** starts a book over). If a later place
  arrives before you turn a page, the book moves there; once you're reading, it's offered instead.
- **Set My Place Here** (the **Go** menu, or a right-click on a word; on the phone, the reader menu's bottom bar)
  is the exception: this page, or that word, becomes the place the book opens at, on your other devices too, also
  when you have read further. Moving the place back is asked first; reading on from there counts as before.
- **What counts as reading a page:** turning a couple of pages to it, or doing anything with its words: selecting
  one, looking it up, a highlight, a note, a bookmark. A page you only jumped to stays on that device. The word
  you last touched marks how far you got: a phone opens on its own screen that holds that point, not at the start
  of the computer's much larger screen. Your furthest highlight or bookmark counts too.
- **Leave a bookmark?** Closing a book (or the app) on a page you did nothing on, and that has no bookmark, asks
  whether to leave one there. **Don't Ask Again**, or **Settings ▸ Reading**, turns the question off.
- **The books themselves:** **Upload Books** puts each book's file in the same Drive folder once; another device
  downloads it when you open it (**Download All Books** gets them all). The phone moves books only on Wi-Fi unless
  you allow mobile data. In the library, a book that is only on another device is marked **On Google Drive**.
- **Nothing is lost by accident:** a sync that would delete more than 10 highlights, notes and bookmarks at once,
  or a book, waits until you say so; **Undo Last Sync** puts back the highlights, notes and bookmarks the last sync
  removed or changed; deleted ones stay in **Recently Deleted**.

</details>

<details>
<summary>More about the phone app</summary>

The same reader on your phone, with the same library, translation, highlights, Notebook, practice and sync. It's
in closed testing on Google Play.

- **Swipe** to turn the page (a tap never turns it). **Tap a word** to select it and see what to do with it, right
  above the word: highlight, Translate, Explain, Dictionary, Listen, note, bookmark, Copy. Press and hold, then drag,
  for several words.
- **The translation sheet** slides up from the bottom; drag its top strip to any height (it remembers), flick it
  down to close it, double-tap the strip to fit the answer again. The arrow at the strip's right, or a flick up,
  makes that sheet full height (the next one opens at its usual height again); at full height the arrow closes it.
  A swipe never turns the page under it.
- **Pinch** for the text size: fingers apart, larger; together, smaller. The text changes as your fingers move.
- **The library** shows the book you're reading in a card with **Continue** and **Practice**; Practice opens
  Flashcards, the Word List or Translate without opening a book. The search is behind the magnifying glass; the
  filter and the order are one line under the card ("All Books · Recently Read"); **Search All Books**, **Go to
  Latest Bookmark** and **Show List** are in the ⋮ menu; **+** adds a book.
- **A word inside a dictionary entry:** tap it to select it, then **Look Up** (or **Copy**) in its small bar.
- **Practice under the book:** flashcards, the Word List and Translate share the screen with the page; drag the edge
  between them to give either one more room, drag or flick it all the way up for the whole screen (and down again for
  the page), or move them above the book (on its left when the phone is on its side). While any of the three is open
  there, a swipe doesn't turn the book's page (a tap still selects a word); the lock in the panel's header, or **Lock the Page
  While Practicing** in Settings, turns that off.
- **Statistics:** the same cards as on the computer; hold one to move it, tap it to open it.
- **Back** goes back a screen; pull down in the library to refresh and sync.

</details>

## Reading, text and themes

- **Turn pages** with the arrow keys, Space or the mouse wheel; **Ctrl+G** goes to a page or a percentage.
- **Aa** sets the font, text size, margins, line spacing and one or two pages; Ctrl+wheel or a pinch changes the
  text size.
- **43 themes**, from dark to paper-white (Ctrl+Shift+T); page turn animations such as the Page Curl above.

<details>
<summary>More about reading</summary>

- **Turn pages:** arrow keys, Page Up and Page Down, Space, the mouse wheel, or the arrows at the window's left and
  right edges (only a narrow strip there: a click in the margin beside the text does nothing). With a translation
  or dictionary card open, the first turn only closes it.
- **Text size:** Ctrl+wheel, Ctrl+= and Ctrl+-, or pinch on a touch screen or touchpad (apart: larger; together:
  smaller).
- **Contents:** the list button in the header (Ctrl+T). The current chapter is marked.
- **Panels your width:** drag the edge between the page and Contents, Search, the Notebook, English Alongside or
  Practice to make the panel wider or narrower; each keeps its width, and a double-click on the edge gives the usual
  one back.
- **Go to a page or point:** Ctrl+G, then a page number or a percentage such as `45%`. Click the progress bar
  to jump there. **Back to Page …** (or Alt+Left) returns to where you were.
- **One page or two:** the two-pages button in the header shows two pages side by side, like an open book, or one
  page. (The **Columns** setting in the **Aa** panel and the View menu is the same choice, with **Automatic**: two
  pages when the window is wide enough.)
- **Pages or time left:** the footer shows the pages left in the chapter. Click it to show the time left instead,
  from your reading speed (learned as you turn pages), and again to switch back.
- **Footnotes** open in a small pop-up next to the reference. **Pictures** open full size when clicked.
- **Menus:** File, Edit, View, Go, Tools, Settings and Help at the top left, each command in one place. Right-click
  a command in a menu to change its shortcut there and then. Ctrl+K lists every command with a search box.
- **Help ▸ Getting Started** (Shift+F1) opens a guide beside the page or the library: every feature and how to use
  it, the common settings (one click opens each), and questions and answers.
- **Settings** window, in tabs, each a few framed groups: **General** (Ctrl+,: languages, the app data folder, the
  library folders), **Reading** (page turns, resetting text and layout, what joins the Word List, the bookmark
  question), **Translation**, **Audio**, **Keyboard Shortcuts** (grouped as the menus are, with a search) and
  **Sync**; the Settings menu opens each. Changes show at once; **OK** keeps them and **Cancel** puts back what you
  changed. The phone's Settings has the same groups on one page, with buttons at the top to go to each.

Page numbers stay the same whatever the text size or the window: one page is 1,800 characters of the book, or
the publisher's own page numbers when the book has them.

</details>

<details>
<summary>More about text, layout and themes</summary>

![The text and layout panel](.github/readme/text-layout.png)

The **Aa** button sets the font (the book's own, the bundled Literata or Atkinson Hyperlegible, or any font on
your computer), text size, line spacing, margins, page width, one or two columns, justification and
hyphenation. **Apply To** decides which books a change is for: all books, all books in that language, or only
this one. Over the page, Ctrl+wheel changes the text size and Ctrl+Shift+wheel the margins; Ctrl+[ and Ctrl+] narrow
and widen the margins too.

**Page Turns** in the same panel (and in **Settings ▸ General**) animates turning the page: Slide, Cover, Uncover,
Fade, Page Curl, Hardcover Flip or Card Flip (or None), with its duration and one of 14 motions (Smooth, Even,
Gentle, Bounce, Springy, Overshoot and more). A click at the middle of either side turns the page; faint **Arrows at
the Sides** show where (they can be turned off there).

![The theme list](.github/readme/themes.png)

43 themes restyle the whole app: Biblioglot's reading themes (Midnight, Paper, Sepia, Slate and more) and
popular dark and light editor schemes. Point at a theme to preview it; the Themes button in the header (or
Ctrl+Shift+T) opens the list. **Match Operating System** follows Windows' light or dark mode.

</details>

## Library and book formats

- **Add Books** or **Add Folder…**, or drop files on the window; the files stay where they are.
- Filter by Reading, Finished, Not Started, language or your own collections; **Continue Reading** reopens the last
  book.
- **Book formats:** EPUB, PDF, Kindle (MOBI, AZW3), FB2, comics and manga, Word and OpenDocument, text, web pages and
  more, all DRM-free.

<details>
<summary>More about the library</summary>

<img src=".github/readme/library.png" align="right" width="420" alt="The library with a Kindle book, a PDF, an EPUB and two comics">

- **Add Books** takes files or a whole folder, or drop them on the window. The files stay where they are.
- A folder added with **Add Folder…** is kept: each time Biblioglot starts, the books put there since are added
  (Settings ▸ General lists the folders). A book already in the library isn't added twice, even under another
  name or in another format (an EPUB and a MOBI of it: the same title and author). An edition in another
  language is a book of its own. A book whose file moved is found again.
- Filter by **Reading**, **Finished**, **Not Started**, by **language**, or by your **collections**: make one with
  **+ New Collection**, then drag books onto it.
- Search by title or author, sort, and switch between covers and a list. Ctrl+wheel over the covers (or Ctrl+= and
  Ctrl+-) makes them bigger or smaller; they re-flow to fit the window.
- **Your own order:** drag a book (or several) to another place, in the covers or the list. The books move as you
  drag, the others making room, and stay where you let go (drag away or press Esc to give up); the sort becomes
  **Custom** with every other book where it was. Books added later come first. **Reset
  Order**, beside the sort, puts them back in the default order (Recently Read). On the phone: hold a book ▸ **Move
  Book**, then tap the book it goes in front of.
- **Continue Reading** at the bottom reopens the last book where you left off.
- A book whose file was moved shows **File Not Found**; right-click it to **Locate File…**.
- Right-click a book for **Edit Details…** (its title and author, here and on your other devices; the file isn't
  changed), **Mark as Finished**, and **Mark as Unread** (the place reached is forgotten on every device; highlights,
  notes, words and reading time stay).
- Signed in to Sync, the books on your other devices show too, marked **On Google Drive**: opening one downloads it.

<br clear="right">

</details>

### Book formats

<details>
<summary>Every format, and how PDFs, scans and comics are shown</summary>

| Kind | Files |
| --- | --- |
| E-books | EPUB (2 and 3), KEPUB, FB2 (also `.fb2.zip`, `.fbz`) |
| PDF and other fixed pages | PDF, XPS and OXPS, DjVu |
| Kindle (without DRM) | MOBI, AZW, AZW3 (KF8), PRC, Palm PDB |
| Comics, manga, graphic novels | CBZ, CBR, CB7, CBT, a ZIP of pictures; JPEG, PNG, GIF, WebP pages |
| Documents | Word (DOCX; the text of old `.doc` files), OpenDocument (ODT), RTF |
| Text and web pages | TXT, Markdown, HTML, calibre's HTMLZ and TXTZ, a zipped web page (Project Gutenberg's `-h.zip`) |
| Help files | CHM |

- Everything works the same in every format: translation, highlights, notes, the word log, search.
- A **PDF** with text reads like any other book: the text flows to the window and the text size, so every word
  can be translated. Paragraphs run on across lines and pages, words split at a line's end are joined again,
  poems keep their lines, and page headers, footers and numbers are left out. Headings come from the type size.
  The PDF's bookmarks are the contents, and **Go to Page** uses its page numbers.
- **Scanned books** (a PDF of page pictures, DjVu) are shown page by page, like comics. A long PDF is added to the
  library quickly: only its details and cover are read until you open it.
- **Comics** fill the window, one page at a time; the page numbers are the pictures, and the footer counts the
  pages left. **Manga** turn right to left (from the comic's ComicInfo.xml, or **View ▸ Pages Right to Left** for
  one book): the left edge and the Left key go forward.

  ![A comic page filling the window](.github/readme/comic.png)
- **CHM** help files open in the order of their own contents.
- Plain text finds its chapters ("Capítulo I", "CHAPTER 2"); a book that doesn't say its language gets it from its
  words.
- Books with DRM (Adobe, Kindle) can't be opened; Biblioglot says so and where they can be read. Biblioglot only
  opens books without DRM: it never removes or works around DRM.

</details>

## Reference

<details>
<summary>Keyboard shortcuts</summary>

Every shortcut can be changed in **Settings ▸ Keyboard Shortcuts…**, or by right-clicking the command in its menu. A command can also have a mouse button: the middle, back
or forward button, with Ctrl, Shift or Alt if you like (**Next Page** and **Previous Page** are there for that).

| Command | Shortcut |
| --- | --- |
| Show Commands | Ctrl+K, Ctrl+Shift+P, F1 |
| Open Book… | Ctrl+O |
| Add Books… | Ctrl+Shift+O |
| Go to Library | Ctrl+L |
| Show or Hide Contents | Ctrl+T |
| Text and Layout… | Ctrl+Shift+A |
| Choose Theme… | Ctrl+Shift+T |
| Go to Page or Percent… | Ctrl+G |
| Translate Selection | Ctrl+E |
| Search This Book… | Ctrl+F |
| Bookmark This Page | Ctrl+D |
| Go to Latest Bookmark | Ctrl+Shift+D |
| Show or Hide Notebook | Ctrl+Shift+N |
| Practice Words | Ctrl+P |
| Back | Alt+Left, Backspace |
| Next Chapter / Previous Chapter | Ctrl+Page Down / Ctrl+Page Up |
| Go to Beginning of Book | Ctrl+Home |
| Start / End of Chapter | Home / End |
| Larger Text / Smaller Text / Default Text Size (covers, in the library) | Ctrl+= / Ctrl+- / Ctrl+0, Ctrl+wheel |
| Wider Margins / Narrower Margins | Ctrl+] / Ctrl+[, Ctrl+Shift+wheel |
| Full Screen (and out of it) | F11 (Esc) |
| Copy | Ctrl+C |
| General… (Settings) | Ctrl+, |
| Getting Started | Shift+F1 |
| Quit | Ctrl+Q |

</details>

<details>
<summary>Linux (experimental)</summary>

The AppImage is built and started automatically on every change, but it hasn't been used on a real Linux
desktop yet. It runs through X11; on a Wayland desktop it uses XWayland, which most desktops turn on by default.

</details>

<details>
<summary>Command line</summary>

```
Biblioglot [book] [--data-folder FOLDER]
Biblioglot [book] --screenshot out.png [--page N | --percent P] [--turn N] [--size WxH]
           [--columns one|two|auto] [--text-size PERCENT] [--font FAMILY] [--theme KEY]
           [--contents] [--palette] [--appearance] [--theme-list] [--practice] [--add-books FOLDER] [--list-view]
Biblioglot --check-translation result.txt
```

`--data-folder` uses that folder for this run only. `--screenshot` draws the window off-screen to a picture and
exits; it never shows a window or a dialog, and it uses a throwaway library. `--check-translation` looks up one
word with Gemini and the saved key (one of the day's free lookups), writes the answer to the file and exits.

</details>

<details>
<summary>Building from source</summary>

C++20, Qt 6 (Widgets, Svg, Sql, Concurrent, Network; TextToSpeech when available) and zlib, built with CMake.

- **Windows:** MSYS2 UCRT64 with `mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,qt6-base,qt6-svg}` (add `qt6-speech` for
  pronunciation). For the single-file
  exe, add `qt6-static` and configure with `-DSTATIC_BUILD=ON -DCMAKE_PREFIX_PATH=<msys2>/ucrt64/qt6-static`.
- **Linux:** Qt 6.5 or newer, zlib, CMake and Ninja.
- **Optional formats**, each used when it is found: libarchive (7-Zip and RAR comics), libwebp (WebP pages),
  DjVuLibre (DjVu), chmlib (CHM). For PDF and XPS, build MuPDF's libraries from its source and pass its folder
  as `-DMUPDF_DIR=<folder>` (the exact `make` command is in `.github/workflows/build-apps.yml`).

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

</details>

<details>
<summary>How it works</summary>

- `src/core/format`: format plug-ins turn a file into a book (metadata, contents, chapters, resources). EPUB is
  read as it is; every other format is turned into HTML chapters in memory (`Convert.h`), so the rest of the app
  doesn't know the difference. 7-Zip and RAR comics use libarchive. PDF and XPS use MuPDF: the text of each
  page is rebuilt into paragraphs and headings (`pdf/PdfFormat.cpp`). Pages shown as pictures (scans, DjVu
  through DjVuLibre) are drawn only when they are shown (`pages/PageBook.h`). CHM files use chmlib.
- `src/core/html`, `src/core/css`: a forgiving HTML parser and the CSS subset books use, with the cascade.
- `src/core/layout`: Biblioglot's own layout engine. Each chapter becomes a flow of paragraphs, images and
  tables with stable character positions, laid out into pages on background threads (with hyphenation by
  Liang's algorithm) and drawn with QPainter. No browser engine is used.
- `src/core/position`: positions as EPUB CFI, which keep working when the text size or window changes.
- `src/core/services`: the book engine (opening, layout cache), the library database (SQLite), adding books, the
  word log, highlights and notes, book search and the system key store.
- `src/core/translate`: translation providers (Gemini, LM Studio, the Word List, the offline dictionaries, the
  offline translator, which runs Bergamot as a separate program) and the service that
  tries them in order and caches answers. `src/translator` is Bergamot as a library for the phone app, built on its
  own with the Android NDK.
- `src/core/practice`: the FSRS scheduler and typed-answer checking for flashcards, and Speak's questions to Gemini.
- `src/core/services/Sync.cpp`: sync between devices, one file per device in the app's folder of Google Drive,
  merged newest-wins with guards against losing anything.
- `src/app`: the desktop windows (Qt Widgets).
- `src/mobile`: the phone app (Qt Quick), built for Android.

</details>

<details>
<summary>Credits</summary>

- Fonts: [Literata](https://github.com/googlefonts/literata) (The Literata Project Authors) and
  [Atkinson Hyperlegible](https://www.brailleinstitute.org/freefont/) (Braille Institute of America), both under
  the SIL Open Font License (`resources/fonts`).
- Hyphenation patterns from the [hyph-utf8](https://github.com/hyphenation/tex-hyphen) project for Spanish,
  English, French, German, Italian and Portuguese, each under its own free license (`resources/hyphenation`).
- Book formats: [MuPDF](https://mupdf.com) (Artifex, AGPL-3.0) for PDF and XPS,
  [DjVuLibre](https://djvu.sourceforge.net) (GPL-2.0 or later) for DjVu, [chmlib](http://www.jedrea.com/chmlib/)
  (LGPL-2.1) for CHM, and [libarchive](https://libarchive.org) (BSD) for 7-Zip and RAR comics.
- The dark and light themes are adjusted from popular editor color schemes (Nord, Dracula, Solarized, Gruvbox,
  Catppuccin, Rosé Pine, Tokyo Night, Everforest, Kanagawa, Ayu, One, Palenight, Night Owl, Cobalt2,
  Synthwave '84, Tomorrow, Monokai, Zenburn) and keep their authors' names.

</details>

## License

Copyright (C) 2026 cincottash. Licensed under the [GNU General Public License v3.0](LICENSE).
