# Reference

[← Guide](README.md)

## Keyboard shortcuts

Every shortcut can be changed in **Settings ▸ Keyboard Shortcuts…**, or by right-clicking the command in its menu. A command can
also have a mouse button: the middle, back or forward button, with Ctrl, Shift or Alt if you like (**Next Page** and **Previous
Page** are there for that).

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
| Explain This Sentence | Ctrl+Shift+E |
| Show English Alongside | Ctrl+Shift+B |
| Search This Book… | Ctrl+F |
| Search All Books… | Ctrl+Shift+F |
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

## Command line

```
Biblioglot [book] [--data-folder FOLDER]
Biblioglot [book] --screenshot out.png [--page N | --percent P] [--turn N] [--size WxH]
           [--columns one|two|auto] [--text-size PERCENT] [--font FAMILY] [--theme KEY]
           [--contents] [--palette] [--appearance] [--theme-list] [--practice] [--add-books FOLDER] [--list-view]
Biblioglot --check-translation result.txt
```

- `--data-folder` uses that folder for this run only.
- `--screenshot` draws the window off-screen to a picture and exits; it never shows a window or a dialog, and it uses a throwaway
  library.
- `--check-translation` looks up one word with Gemini and the saved key (one of the day's free lookups), writes the answer to the
  file and exits.

## Credits

- **Fonts:** [Literata](https://github.com/googlefonts/literata) (The Literata Project Authors),
  [Atkinson Hyperlegible](https://www.brailleinstitute.org/freefont/) (Braille Institute of America) and, for the statistics,
  [Inter](https://github.com/rsms/inter) (The Inter Project Authors), all under the SIL Open Font License (`resources/fonts`).
- **Hyphenation patterns** from the [hyph-utf8](https://github.com/hyphenation/tex-hyphen) project for Spanish, English, French,
  German, Italian and Portuguese, each under its own free license (`resources/hyphenation`).
- **Book formats:** [MuPDF](https://mupdf.com) (Artifex, AGPL-3.0) for PDF and XPS, [DjVuLibre](https://djvu.sourceforge.net)
  (GPL-2.0 or later) for DjVu, [chmlib](http://www.jedrea.com/chmlib/) (LGPL-2.1) for CHM, and [libarchive](https://libarchive.org)
  (BSD) for 7-Zip and RAR comics.
- **Dictionaries and the offline translator:** [their sources and licenses](translating.md#offline-dictionaries).
- **The dark and light themes** are adjusted from popular editor color schemes (Nord, Dracula, Solarized, Gruvbox, Catppuccin, Rosé
  Pine, Tokyo Night, Everforest, Kanagawa, Ayu, One, Palenight, Night Owl, Cobalt2, Synthwave '84, Tomorrow, Monokai, Zenburn) and
  keep their authors' names.
