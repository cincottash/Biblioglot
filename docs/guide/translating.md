# Translating

[← Guide](README.md)

![Don Quijote with a word's dictionary card open: its meanings, Highlight, Translate With and Flip to Spanish](../../.github/screenshot.png)

- **A word:** right-click it ▸ **Translate** (<kbd>Ctrl</kbd>+<kbd>E</kbd>); on the phone, tap it.
- **A sentence:** right-click ▸ **Explain This Sentence** (<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>E</kbd>).
- **A passage:** select it, then **Translate**.

## A word or a passage

Right-click a word (it's selected for you) or a selection and choose **Translate**, or select and press
<kbd>Ctrl</kbd>+<kbd>E</kbd>. Translate is always first in the menu, which also has Dictionary, Copy, Search the Web and
Search Wikipedia.

- **A word** opens as a dictionary card, all in English but the word itself: each part of speech with its meanings, the
  one in that sentence first, and its dictionary form ("tenía": a form of tener). **Flip to Spanish** turns it over to
  the Spanish definitions.
- **A passage** shows its translation, with **Copy**.
- **Hear Pronunciation** and **Highlight** are at the top right. Highlight highlights the word in the color you used
  last, without another right-click. Click it again to remove the highlight, which also takes that place out of the Word
  List; the word itself goes with its last place, and **Undo** brings both back.
- **Translate With**, under an answer, has a button for each engine that can answer (**Dictionary**, **Gemini**,
  **LM Studio**, **Offline**): click one for its answer, and another to go back. On the phone these buttons are always at
  the bottom of the sheet, however long the answer is.

Prefer the pop-up as soon as you select? Turn on **Tools ▸ Translation ▸ Translate When Text Is Selected**.

**Any size you like:** drag the edges or corner of the translation pop-up, the Dictionary card or a footnote (the grip at
its bottom right) to make it bigger or smaller. It keeps that width, and takes at most that height (a short answer stays
small, a long one scrolls); double-click the grip for the automatic size again. On the phone, drag the top edge of the
translation sheet or the Dictionary card.

## The Dictionary card

**Dictionary** (right-click a word) opens the word's whole entry, laid out like a printed dictionary: its forms and
origin, each part of speech, numbered senses with their labels (colloquial, Mexico…) and examples. A verb form opens its
verb ("dijo" → decir). **Full Definition** opens the entry on Wiktionary; **Translate** switches to the translation
pop-up. Spanish books use the Spanish definitions download below; English books, the English one.

![The Dictionary card for "ingenioso"](../../.github/readme/dictionary.png)

**The card turns over** like a flashcard: one side all in the book's language (the definitions), the other all in English
(the meanings). **Flip to English** / **Flip to Spanish** at its bottom right turns it. The sides come from Gemini or LM
Studio when they answer, else from the offline dictionaries (the Spanish definitions and the Spanish–English entry). Flip
is always there: a side with nothing on it says why, and offers the download.

![The Dictionary card's Spanish side](../../.github/readme/dictionary-flip.png)

**Look up a word inside an entry:** right-click a word of the definition ▸ **Look Up** (a double-click selects a word, as
on the page; on the phone, tap it) and the card shows that word's entry, with **‹ Back to …** to return. Handy for
learning to read the Spanish definitions themselves.

## A whole sentence, or a whole page

- **Explain This Sentence** (right-click, or <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>E</kbd>): the sentence in your
  language, with short notes on how it works (verb forms, pronouns, idioms, old words).
- **Show English Alongside** (View menu, <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>B</kbd>; for a Spanish speaker, Spanish)
  is a work in progress for now: the command is there and says so. It will show your language for every paragraph on the
  page in a panel beside it, a page at a time.

## Which engine answers

![Settings, Translation Order: Gemini, LM Studio, the offline dictionaries, the offline translator](../../.github/readme/translation-order.png)

A single word starts with the offline dictionary's entry, when it has the word. Everything else is answered by one engine
at a time, in the order of **Settings ▸ Translation ▸ Translation Order** (on the phone, **Settings › Translation
Order**). **Move Up** and **Move Down** change it. At first it is:

1. **Google's Gemini** (free tier, no card needed)
2. **LM Studio** on your own computer (optional)
3. the **offline dictionaries**
4. the **offline translator**

Last of all comes what your **Word List** already says (a meaning saved for another sentence may not fit this one).

- **The next one is asked** only when the one before can't answer or is switched off (**Settings ▸ Translation**), or when
  Gemini or LM Studio takes longer than its **Wait** time there over a word or passage (2.5 seconds at first). Its late
  answer doesn't replace the one showing, and is kept for next time.
- **Every Gemini and LM Studio answer is kept,** so looking up the same words again costs nothing and works offline. A
  kept answer follows the same order (Gemini's is used while Gemini is on).
- **Stop, Retry, Go Back:** while Gemini is being asked, **Stop** (or <kbd>Esc</kbd>) ends the question; an answer that was
  there before comes back. When Gemini doesn't answer in time, the box says so and offers **Retry** and **Go Back**.

## Setting up Gemini

1. Get a free key at [aistudio.google.com/apikey](https://aistudio.google.com/apikey).
2. Paste it in **Settings ▸ Translation…**. **Test** looks up one word to check it works.

The key is kept in Windows Credential Manager (or the system's key store on Linux), never in a file.

- **When Gemini's free limit for the day is used up,** a lookup that would ask Gemini asks you first: **Ask Gemini
  Anyway**, or go on with the next engine (**Use the Offline Dictionary**, say). The question says when the limit renews. A
  word Gemini answered before shows its kept answer without asking.
- **Gemini for explanations only:** turn on **Tools ▸ Translation ▸ Use Gemini Only for Explain This Sentence** and Gemini
  answers only **Explain This Sentence**. Words, passages and the paragraphs alongside then come from the offline
  dictionaries and the offline translator (or LM Studio, when it's on and running).

## Keeping text offline

Gemini is the only engine that sends text over the internet, so turning off **Use Gemini** keeps every book offline. **Keep
This Book Offline** does it for the open book only. Both are in **Settings ▸ Translation**, and in the translation settings
window, which also counts the books kept offline.

## Your language, and language packs

**English or Spanish.** Biblioglot's menus, buttons and messages, its translations and its explanations are all in the
language you choose, and so are its numbers ("30,6 MB" in Spanish, unless the computer itself is set to a Spanish-speaking
country's own format). A Spanish speaker reads English books with Spanish meanings, the same way an English speaker reads
Spanish ones.

A **language pack** holds a language's dictionary, its definitions and the offline translator. The first start offers them;
**Settings ▸ General…** changes them later (Download, Uninstall) and changes your language (**Restart Now** reopens the
window in it). The app itself stays small. Only languages with every part are offered, in both directions: English and
Spanish, so far.

### Offline dictionaries

They come in the language packs, or one by one in the translation settings, and answer single words first, with no
internet.

| Dictionary | Size | What's in it |
|---|---|---|
| **Spanish → English** | 31 MB | 120,000 words from [Wiktionary](https://en.wiktionary.org) (CC BY-SA 4.0), with verb forms ("tenía" → tener). [Release](https://github.com/cincottash/Biblioglot/releases/tag/dictionary-es-en-1) |
| **English definitions** | 11 MB | For English books: 160,000 words and names from [Open English WordNet](https://github.com/globalwordnet/english-wordnet) (CC BY 4.0), with their forms ("ran" → run, "studies" → study). [Release](https://github.com/cincottash/Biblioglot/releases/tag/dictionary-en-1) |
| **Spanish definitions** | 46 MB | For the Dictionary card: 148,000 Spanish words defined in Spanish, from the [Spanish Wiktionary](https://es.wiktionary.org) (CC BY-SA 4.0). [Release](https://github.com/cincottash/Biblioglot/releases/tag/dictionary-es-es-1) |
| **English → Spanish** | 6 MB | For Spanish speakers: 74,000 English words with their Spanish meanings and 84,000 forms ("went" → go), from the English Wiktionary's translation tables and the Spanish Wiktionary's English entries (CC BY-SA 4.0), common words first. [Release](https://github.com/cincottash/Biblioglot/releases/tag/dictionary-en-es-2) |

They look past an article and a plural: "el mango" finds **mango**, "las lanzas" finds **lanza** (unless the dictionary has
the whole phrase, as with "La Mancha").

### The offline translator

An optional download of 30 MB in the same place. It translates sentences and pages with no internet, in a fraction of a
second, when Gemini and LM Studio can't. It's [Bergamot](https://github.com/browsermt/bergamot-translator), the engine
Firefox translates with, and Mozilla's models (MPL 2.0). Spanish → English comes with it, and English → Spanish (25 MB)
with the English pack for Spanish speakers, or from **Translate** itself, which offers it when you translate that way.

The phone has it too: the engine is part of the app, and **Settings › Translation › Offline Translator** (or
**Translate**) downloads the model for each direction.

Its translations are plainer than Gemini's and weaker on old Spanish, so they aren't kept: Gemini's answer replaces them
once online. [Release](https://github.com/cincottash/Biblioglot/releases/tag/offline-translator-1),
[English → Spanish model](https://github.com/cincottash/Biblioglot/releases/tag/translator-en-es-1).

## Hearing it

![The right-click menu of a selection, with Read Aloud](../../.github/readme/selection-menu.png)

- **Read Aloud** (right-click a selection, or the command list) reads the selected words in the book's language; **Stop
  Reading Aloud** in the same menu stops it.
- **A word you translate is read aloud** as its answer comes (up to four words; passages aren't), unless you turn off
  **Read Words Aloud When Translated**: in the translation's own settings (the button beside the speaker, with the speed
  and the volume) or in **Settings ▸ Audio…**.
- **Hear Pronunciation** and Read Aloud use the computer's own voices. **Settings ▸ Audio…** sets the speed, the volume and
  a voice for each language, with **Play Sample** to hear it.
- **A voice is missing?** The pop-up says so. Windows: add a voice for the book's language (free) in Settings ▸ Time &
  Language ▸ Speech. Linux: speech-dispatcher with espeak-ng.
