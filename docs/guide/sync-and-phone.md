# Sync and the phone

[← Guide](README.md)

## Sync

![Settings, Sync: signed in with Google, Sync Automatically on](../../.github/readme/settings-sync.png)

**Settings ▸ Sync** (on the phone, **Settings › Sync**): sign in with the same Google account on each device, and your places,
highlights, notes, bookmarks, Word List, flashcards, reading statistics, settings and books stay the same everywhere. They're
kept in a hidden folder of your own Google Drive that only Biblioglot can see; your API keys stay on each device.

**Sync Automatically** syncs at the start, when a book opens or closes, every 5 minutes, 15 seconds after you stop reading (at
once if you switch to another program first), when you come back after a while, and on closing.

### Where you stopped

- **A book opens at the furthest place read on any device,** and that place never goes backwards: go back and reread or mark up
  an earlier chapter, and the book still opens where you got to (**Back to Page …** returns to the page you were rereading;
  **Mark as Unread** starts a book over). If a later place arrives before you turn a page, the book moves there; once you're
  reading, it's offered instead.
- **Set My Place Here** (the **Go** menu, or a right-click on a word; on the phone, **My Place** at the bottom of the reader's menu) is the
  exception: this page, or that word, becomes the place the book opens at, on your other devices too, also when you have read
  further. Moving the place back is asked first; reading on from there counts as before.
- **What counts as reading a page:** turning a couple of pages to it, or doing anything with its words: selecting one, looking
  it up, a highlight, a note, a bookmark. A page you only jumped to stays on that device. The word you last touched marks how
  far you got: a phone opens on its own screen that holds that point, not at the start of the computer's much larger screen. Your
  furthest highlight or bookmark counts too.
- **Leave a bookmark?** Closing a book (or the app) on a page you did nothing on, and that has no bookmark, asks whether to
  leave one there. **Don't Ask Again**, or **Settings ▸ Reading**, turns the question off.

### The books themselves

**Upload Books** puts each book's file in the same Drive folder once; another device downloads it when you open it (**Download
All Books** gets them all). The phone moves books only on Wi-Fi unless you allow mobile data. In the library, a book that is only
on another device is marked **On Google Drive**.

### Nothing is lost by accident

A sync that would delete more than 10 highlights, notes and bookmarks at once, or a book, waits until you say so. **Undo Last
Sync** puts back the highlights, notes and bookmarks the last sync removed or changed; deleted ones stay in **Recently Deleted**.

## The phone app

The same reader on your Android phone, with the same library, translation, highlights, Notebook, practice and sync. It's in
closed testing on Google Play.

<p align="center">
  <img src="../../.github/readme/phone-translate.png" width="24%" alt="The phone: a word's meaning in the translation sheet">
  <img src="../../.github/readme/phone-menu.png" width="24%" alt="The phone: highlights on the page and the reading menu">
  <img src="../../.github/readme/phone-notebook.png" width="24%" alt="The phone: the Notebook with a bookmark and highlights">
  <img src="../../.github/readme/phone-practice.png" width="24%" alt="The phone: a flashcard">
</p>

- **Swipe** to turn the page (a tap never turns it).
- **Tap a word** to select it and see what to do with it, right above the word: highlight, Translate, Explain, Dictionary,
  Listen, note, bookmark, Copy. Press and hold, then drag, for several words.
- **The translation sheet** slides up from the bottom; drag its top strip to any height (it remembers), flick it down to close
  it, double-tap the strip to fit the answer again. The arrow at the strip's right, or a flick up, makes that sheet full height
  (the next one opens at its usual height again); at full height the arrow closes it. A swipe never turns the page under it.
  The buttons for the other engines (**Dictionary**, **Gemini**, **LM Studio**, **Offline**) stay at its bottom.
- **A word inside a dictionary entry:** tap it to select it, then **Look Up** (or **Copy**) in its small bar.
- **Pinch** for the text size: fingers apart, larger; together, smaller. The text changes as your fingers move.
- **The app's own text** (menus, buttons, lists) follows Android's font size (Android's Settings ▸ Display ▸ Font size), up to
  1.6 times the usual size. The book keeps the size you give it.
- **The library** shows the book you're reading in a card with **Continue** and **Practice**; Practice opens Flashcards, the
  Word List or Translate without opening a book. The search is behind the magnifying glass; the filter and the order are one line
  under the card ("All Books · Recently Read"); **Search All Books**, **Go to Latest Bookmark** and **Show List** are in the ⋮
  menu; **+** adds a book. Press and hold a book for its menu: **Details**, collections, **Mark as Finished** and more.
- **Practice under the book:** flashcards, the Word List and Translate share the screen with the page; drag the edge between them
  to give either one more room, drag or flick it all the way up for the whole screen (and down again for the page), or move them
  above the book (on its left when the phone is on its side). While any of the three is open there, a swipe doesn't turn the
  book's page (a tap still selects a word); the lock in the panel's header, or **Lock the Page While Practicing** in Settings,
  turns that off.
- **Statistics:** the same cards as on the computer. Tap one to open it; hold it to move it, or let it go for its menu.
- **Back** goes back a screen; pull down in the library to refresh and sync.

### Audiobooks on the phone

**Books** and **Audiobooks** at the top of the library switch between the two. The phone plays audiobooks that are on the phone:
copy a folder over, then **+** (**Add Audiobook**) and choose it. It can be one audiobook, or a folder with one folder for each.
Nothing is copied, uploaded or synced; the place in each is kept on the phone.

<p align="center">
  <img src="../../.github/readme/phone-audiobooks.png" width="30%" alt="The phone: the library's audiobooks, each with how much is left, and the bar of the one that plays">
  <img src="../../.github/readme/phone-audiobook.png" width="30%" alt="The phone: an audiobook's page with its cover, the chapter's time line and the buttons">
</p>

- **Its page:** play, 15 seconds back, 30 seconds on, the previous and the next chapter; drag the time line to any place in the
  chapter. The list at the top right has the chapters. **Speed** goes from 0.75 to 3. **Sleep Timer** stops after some minutes or
  at the end of the chapter.
- **Leave the page**, turn the screen off or open another app, and the sound goes on. The bar at the bottom of the app pauses it;
  tap it for the page again. Android's own controls, on the lock screen and in the notifications, do the same.
- A phone call, or headphones pulled out, pause it.
- **Hold one** ▸ **Remove from Library…** takes it off the list. Its files stay on the phone.
