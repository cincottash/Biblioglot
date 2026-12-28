# Library and book formats

[← Guide](README.md)

![The library with a Kindle book, a PDF, an EPUB and two comics](../../.github/readme/library.png)

## Adding books

- **Add Books** takes files or a whole folder, or drop them on the window. The files stay where they are.
- A folder added with **Add Folder…** is kept: each time Biblioglot starts, the books put there since are added (Settings ▸
  General lists the folders).
- A book already in the library isn't added twice, even under another name or in another format (an EPUB and a MOBI of it: the
  same title and author). An edition in another language is a book of its own.
- A book whose file moved is found again. When it isn't, it shows **File Not Found**; right-click it to **Locate File…**.
- Signed in to [Sync](sync-and-phone.md#sync), the books on your other devices show too, marked **On Google Drive**: opening one
  downloads it.

## Finding and arranging them

- **Continue Reading** at the bottom reopens the last book where you left off.
- **Filter** by **Reading**, **Finished**, **Not Started**, by **language**, or by your **collections**: make one with **+ New
  Collection**, then drag books onto it.
- **Search** by title or author, sort, and switch between covers and a list. <kbd>Ctrl</kbd>+wheel over the covers (or
  <kbd>Ctrl</kbd>+<kbd>=</kbd> and <kbd>Ctrl</kbd>+<kbd>-</kbd>) makes them bigger or smaller; they re-flow to fit the window.
- **Your own order:** drag a book (or several) to another place, in the covers or the list. The books move as you drag, the others
  making room, and stay where you let go (drag away or press <kbd>Esc</kbd> to give up); the sort becomes **Custom** with every
  other book where it was. Books added later come first. **Reset Order**, beside the sort, puts them back in the default order
  (Recently Read). On the phone: hold a book ▸ **Move Book**, then tap the book it goes in front of.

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
