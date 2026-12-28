# Development

[← Guide](README.md)

## Building from source

C++20, Qt 6 (Widgets, Svg, Sql, Concurrent, Network; TextToSpeech when available) and zlib, built with CMake.

- **Windows:** MSYS2 UCRT64 with `mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,qt6-base,qt6-svg}` (add `qt6-speech` for pronunciation).
  For the single-file exe, add `qt6-static` and configure with
  `-DSTATIC_BUILD=ON -DCMAKE_PREFIX_PATH=<msys2>/ucrt64/qt6-static`.
- **Linux:** Qt 6.5 or newer, zlib, CMake and Ninja.
- **Optional formats**, each used when it is found: libarchive (7-Zip and RAR comics), libwebp (WebP pages), DjVuLibre (DjVu),
  chmlib (CHM). For PDF and XPS, build MuPDF's libraries from its source and pass its folder as `-DMUPDF_DIR=<folder>` (the exact
  `make` command is in `.github/workflows/build-apps.yml`).

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## How it works

- `src/core/format`: format plug-ins turn a file into a book (metadata, contents, chapters, resources). EPUB is read as it is; every
  other format is turned into HTML chapters in memory (`Convert.h`), so the rest of the app doesn't know the difference. 7-Zip and
  RAR comics use libarchive. PDF and XPS use MuPDF: the text of each page is rebuilt into paragraphs and headings
  (`pdf/PdfFormat.cpp`). Pages shown as pictures (scans, DjVu through DjVuLibre) are drawn only when they are shown
  (`pages/PageBook.h`). CHM files use chmlib.
- `src/core/html`, `src/core/css`: a forgiving HTML parser and the CSS subset books use, with the cascade.
- `src/core/layout`: Biblioglot's own layout engine. Each chapter becomes a flow of paragraphs, images and tables with stable
  character positions, laid out into pages on background threads (with hyphenation by Liang's algorithm) and drawn with QPainter. No
  browser engine is used.
- `src/core/position`: positions as EPUB CFI, which keep working when the text size or window changes.
- `src/core/services`: the book engine (opening, layout cache), the library database (SQLite), adding books, the word log, highlights
  and notes, book search and the system key store.
- `src/core/translate`: translation providers (Gemini, LM Studio, the Word List, the offline dictionaries, the offline translator,
  which runs Bergamot as a separate program) and the service that tries them in order and caches answers. `src/translator` is
  Bergamot as a library for the phone app, built on its own with the Android NDK.
- `src/core/practice`: the FSRS scheduler and typed-answer checking for flashcards, and Speak's questions to Gemini.
- `src/core/services/Sync.cpp`: sync between devices, one file per device in the app's folder of Google Drive, merged newest-wins
  with guards against losing anything.
- `src/app`: the desktop windows (Qt Widgets).
- `src/mobile`: the phone app (Qt Quick), built for Android.
