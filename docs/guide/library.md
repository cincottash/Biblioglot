# Library and book formats

[← Guide](README.md)

![The library with a Kindle book, a PDF, an EPUB and two comics](../../.github/readme/library.png)

## Adding books

- **Add Books** takes files or a whole folder, or drop them on the window. The files stay where they are. **Cancel**, beside the
  count, stops it; the books added so far stay.
- A folder added with **Add Folder…** is kept: each time Biblioglot starts, the books put there since are added (Settings ▸
  General lists the folders). It asks where the books stay: [on this computer only](#folders-that-stay-on-this-computer), or
  synced with your other devices.
- A book already in the library isn't added twice, even under another name or in another format (an EPUB and a MOBI of it: the
  same title and author). An edition in another language is a book of its own.
- A book whose file moved is found again. When it isn't, it shows **File Not Found**; right-click it to **Locate File…**.
- Signed in to [Sync](sync-and-phone.md#sync), the books on your other devices show too, marked **On Google Drive**: opening one
  downloads it.

## Folders that stay on this computer

![A folder of Project Gutenberg's books among the others, each marked with a small computer](../../.github/readme/library-local.png)

For a folder of thousands of books, such as all of Project Gutenberg. **Add Folder…** counts what is in the folder first and asks
**Where These Books Stay**:

- **This Computer Only:** never uploaded to Google Drive and never listed on other devices. The books are listed by their names,
  without being opened one by one, so 78,000 of them are there in about half a minute and scroll and search at once. A folder of
  more than 500 books starts on this choice.
- **Sync With Other Devices:** as every book added by hand. For more than 500 books it asks once more.

**Project Gutenberg's books** show the covers inside their files, read as you scroll; no copies of them are kept. When its own
list (`pg_catalog.csv`) is in the folder, titles, authors, languages and topics come from it. **Get Full List (127 MB)**, in a
book's [details](#a-books-details), fetches its longer list once: descriptions, reading levels, periods and how often each book is
downloaded. About 37 MB of it stay on this computer.

Once there is such a folder:

- Its books are among all the others, marked with a small computer. **Show**, above the books, lists **All Books**, those **Only on
  This Computer**, or those **Synced With Other Devices**.
- **Own Section for Local Folders**, in the same menu, takes them out of All Books and gives each folder its own line on the left.
- Opening one of its books keeps your place, highlights and words on this computer, like any book; they aren't synced. Right-click
  it ▸ **Sync This Book** to have it on your other devices too.
- Settings ▸ General lists every folder with what is in it, and can change one from **This Computer Only** to **Synced** or back, or
  remove it. No file is ever deleted.

## A book's details

![Abel Sánchez by Miguel de Unamuno: its cover, the language, reading level, popularity, topics and a description, with Add to Collection and Open](../../.github/readme/book-details.png)

Point at a cover and click the round **i** on it, or right-click the book ▸ **Details**: the cover, author, language and how far
you've read. A Project Gutenberg book also shows its topics and when it was published online and, with the full list, its reading
level, popularity and a description. **Add to Collection** and **Open** are there too. On the phone: press and hold a book ▸
**Details**.

For a book in Spanish it also says whether that is Spain's Spanish or Latin America's: **Spanish (Spain)**, with the words it was
told from under it ("From its words: “vosotros”, “habéis”, “os”"). Biblioglot works it out from the text, since most files only say
"Spanish". It can't tell one Latin American country from another, and it leaves out what it can't tell for sure: books with too
little dialogue, PDFs and scanned books, and old ones (Project Gutenberg's, and those from before the spelling reform of 1959).

## Audiobooks

![An audiobook's page: its cover, the chapter's time line, the buttons, and the list of chapters](../../.github/readme/audiobook.png)

**File ▸ Add Audiobooks Folder…** (or **Add Books ▸ Add Audiobooks Folder…**) takes a folder with one folder per audiobook, or a
single `.m4b` file for each. Audiobooks in a folder of books are found too, unless **Skip Audio Files** is ticked. They are listed
under **Audiobooks** on the left, apart from the books, and stay on this computer only.

- **Its page** shows the chapters and how long each is. Play, 15 seconds back, 30 seconds on, the previous and the next chapter;
  drag the time line to any place. **Speed** goes from 0.75 to 3, kept for each audiobook. **Sleep Timer** stops after some minutes
  or at the end of the chapter.
- **Leave the page** and the sound goes on, while you read too. The bar at the bottom of the window has the same buttons; click the
  title there to go back to the page, and × to close the audiobook.
- **The place** is kept, so it goes on where it stopped. **Listening** and **Finished** list the ones begun and heard to the end.
- Keys on the page: <kbd>Space</kbd> plays and pauses, <kbd>←</kbd> and <kbd>→</kbd> skip, <kbd>Page Up</kbd> and
  <kbd>Page Down</kbd> change the chapter. The keyboard's Play/Pause key works everywhere in the app.
- **Files:** MP3, M4B, M4A, AAC, FLAC and WAV, and on Linux also OGG, OPUS and SPX. Chapter names and the cover come from the
  files when they have them. A folder with the same book in several formats plays the one that works everywhere. (On Windows a
  FLAC file always plays at normal speed.)

On the phone they are under **Audiobooks**, at the top of the library: see [the phone app](sync-and-phone.md#audiobooks-on-the-phone).

## Finding and arranging them

- **Continue Reading** at the bottom reopens the last book where you left off.
- **Filter** by **Reading**, **Finished**, **Not Started**, by **language**, or by your **collections**.
- **Collections:** make one with **+ New Collection**, then right-click it ▸ **Add Books From Library…** (also under **Add Books**
  while it shows): [filter](#only-some-of-thousands) or search, tick one, a range with <kbd>Shift</kbd>, or all of them, and they
  are added at once, however many they are. Or drag books onto it. Books of
  [a folder that stays on this computer](#folders-that-stay-on-this-computer) can be in a collection too. On the phone: the ⋮ menu
  while the collection shows, or press and hold it in the filter.
- **Search** by title or author, sort, and switch between covers and a list. <kbd>Ctrl</kbd>+wheel over the covers (or
  <kbd>Ctrl</kbd>+<kbd>=</kbd> and <kbd>Ctrl</kbd>+<kbd>-</kbd>) makes them bigger or smaller; they re-flow to fit the window.
- **Your own order:** drag a book (or several) to another place, in the covers or the list. The books move as you drag, the others
  making room, and stay where you let go (drag away or press <kbd>Esc</kbd> to give up); the sort becomes **Custom** with every
  other book where it was. Books added later come first. **Reset Order**, beside the sort, puts them back in the default order
  (Recently Read). On the phone: hold a book ▸ **Move Book**, then tap the book it goes in front of.

### Only some of thousands

![Add Books to "Novelas": Spanish and Novels are ticked and the library's own books left out, which leaves 299 books, all selected](../../.github/readme/add-books-filters.png)

**Add Books From Library…** has filters at its left: where a book comes from, language, topic, period, reading level, popularity
and status. Click one to see only those; click again to leave those out (a red cross); a third click turns it off. The numbers
show how many books each would leave. **Select All** then ticks what is shown, and **Clear Filters** starts over. Topics come with
Project Gutenberg's own list; period, reading level and popularity with its [full list](#folders-that-stay-on-this-computer). On
the phone: **Language** and **Status**, under the search.

Right-click a book for:

- **Edit Details…:** its title and author, here and on your other devices; the file isn't changed.
- **Mark as Finished**
- **Mark as Unread:** the place reached is forgotten on every device; highlights, notes, words and reading time stay.

## Book formats

| Kind | Files |
| --- | --- |
| E-books | EPUB (2 and 3), KEPUB, FB2 (also `.fb2.zip`, `.fbz`) |
| PDF and other fixed pages | PDF, XPS and OXPS, DjVu |
| Kindle (without DRM) | MOBI, AZW, AZW3 (KF8), PRC, Palm PDB |
| Comics, manga, graphic novels | CBZ, CBR, CB7, CBT, a ZIP of pictures; JPEG, PNG, GIF, WebP pages |
| Documents | Word (DOCX; the text of old `.doc` files), OpenDocument (ODT), RTF |
| Text and web pages | TXT, Markdown, HTML, calibre's HTMLZ and TXTZ, a zipped web page (Project Gutenberg's `-h.zip`) |
| Help files | CHM |

Everything works the same in every format: translation, highlights, notes, the word log, search.

**Books with DRM** (Adobe, Kindle) can't be opened; Biblioglot says so and where they can be read. Biblioglot only opens books
without DRM: it never removes or works around DRM.

### PDFs

![A PDF of the Spanish Constitution read as flowing text](../../.github/readme/pdf.png)

A PDF with text reads like any other book: the text flows to the window and the text size, so every word can be translated.
Paragraphs run on across lines and pages, words split at a line's end are joined again, poems keep their lines, and page headers,
footers and numbers are left out. Headings come from the type size. The PDF's bookmarks are the contents, and **Go to Page** uses
its page numbers.

**Scanned books** (a PDF of page pictures, DjVu) are shown page by page, like comics. A long PDF is added to the library quickly:
only its details and cover are read until you open it.

### Comics and manga

![A comic page filling the window](../../.github/readme/comic.png)

Comics fill the window, one page at a time; the page numbers are the pictures, and the footer counts the pages left. **Manga** turn
right to left (from the comic's ComicInfo.xml, or **View ▸ Pages Right to Left** for one book): the left edge and the Left key go
forward.

### Other formats

- **CHM** help files open in the order of their own contents.
- Plain text finds its chapters ("Capítulo I", "CHAPTER 2").
- A book that doesn't say its language gets it from its words.
