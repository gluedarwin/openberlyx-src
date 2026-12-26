# BerlyxOffice

BerlyxOffice is a five-application office and creative suite for OpenBerlyx, written in pure LuaJIT for the OpenBerlyx GUI toolkit (`gui/ob.lua`). It uses no C code, no FFI, no third-party Lua libraries, no shell commands and no network. Every file format reader and writer (ZIP, deflate, XML, PNG, JPEG, PDF, WAV, MP3 inspection, MP4/MJPEG, DOCX, XLSX, PPTX) is implemented in Lua inside this directory.

| App | Name | Purpose |
| --- | --- | --- |
| `nevis.lua` | Nevis | Word processor (paragraphs, Markdown/TXT/DOCX/PDF) |
| `bechin.lua` | Bechin | Spreadsheet (CSV/XLSX) |
| `neshoon.lua` | Neshoon | Presentations (PPTX, MJPEG MP4 slideshow) |
| `khoon.lua` | Khoon | Audio workstation, offline (KHON/WAV, MP3 inspect only) |
| `kesh.lua` | Kesh | Layered paint (KESH/PNG/JPG, SVG import) |
| `launch.lua` | Hub | One window with buttons for all five apps |

Every window title has the form `<App> - <Document> - BerlyxOffice`.

## OpenBerlyx build

Choose BerlyxOffice in the Store, select Install and then Open. The suite is bundled under `/usr/share/berlyxoffice`. Save before closing the window.

## Layout

```
apps/berlyxoffice/
  launch.lua            hub window (all apps in one process)
  nevis.lua bechin.lua neshoon.lua khoon.lua kesh.lua   app entry points
  selftest.lua          headless self-test for all apps
  selftest_<app>.lua    headless self-test for one app
  common/
    compat.lua          Lua 5.1/LuaJIT helpers, pure-Lua bit fallback, base64
    fs.lua              file I/O, crash-safe temp+rename save, file size check
    format.lua          capability descriptions and pre-save reporting
    image.lua           RGBA raster image model and drawing
    font.lua            5x7 bitmap alphabet (slide video frames)
    serialize.lua       JSON-like and INI-like serialisers
    ui.lua              shared chrome: titles, dialog, file bar, pre-save dialog
  formats/
    crc32.lua deflate.lua zip.lua xml.lua
    png.lua jpeg.lua svg.lua
    pdf.lua wav.lua mp3.lua mp4.lua
    docx.lua xlsx.lua pptx.lua csv.lua doc.lua keshfmt.lua khon.lua
  apps/
    nevis.lua bechin.lua neshoon.lua khoon.lua kesh.lua   app modules
  tests/
    run.lua <app>_test.lua
  README.md PLATFORM_NOTES.md PLATFORM_GAPS.md FORMAT_GAPS.md
```

## Launching in OpenBerlyx

The OS desktop launcher only knows the port apps embedded at build time (`desktop/ports.c`, `gui/apps/*.lua`), so BerlyxOffice is started from the OpenBerlyx **Terminal** with the GUI host:

```
gui /Home/Documents/BerlyxOffice/launch.lua
```

Copy this folder to `/Home/Documents/BerlyxOffice` (or any folder in the user tree; keep the folder structure). Each app can also be started alone:

```
gui /Home/Documents/BerlyxOffice/nevis.lua
gui /Home/Documents/BerlyxOffice/bechin.lua
gui /Home/Documents/BerlyxOffice/neshoon.lua
gui /Home/Documents/BerlyxOffice/khoon.lua
gui /Home/Documents/BerlyxOffice/kesh.lua
```

All shared files are below 32 KiB (largest: `formats/jpeg.lua`, ~26 KiB), so they fit the OpenBerlyx per-file limit.

Saving: type the file path in the path bar, then press a save button. Before every save a dialog shows the capability report for that format (what is supported and what is dropped); press **Continue** to write or **Cancel** to stop. Writes go to a temporary file and are renamed over the destination (`common/fs.lua`).

## Headless self-tests

Each app has a self-test that needs no window and no display. Run all of them, or one app:

```
gui /Home/Documents/BerlyxOffice/selftest.lua
gui /Home/Documents/BerlyxOffice/selftest_kesh.lua
gui /Home/Documents/BerlyxOffice/selftest_nevis.lua
gui /Home/Documents/BerlyxOffice/selftest_bechin.lua
gui /Home/Documents/BerlyxOffice/selftest_neshoon.lua
gui /Home/Documents/BerlyxOffice/selftest_khoon.lua
```

The script prints `PASS` / `FAIL` lines and `SELFTEST RESULT: ALL PASS` (or the number of failures). The same scripts also run on any host Lua 5.1+ interpreter (`luajit selftest.lua` or `lua selftest.lua`). The tests cover the shared format layer and each app's document logic (no GUI widgets).

## Format support matrix

Legend: yes = read and write, partial = limited read, inspect = metadata only, no = refused with a clear message.

| Format | Nevis | Bechin | Neshoon | Khoon | Kesh |
| --- | --- | --- | --- | --- | --- |
| `.kesh` (native layers) | | | | | yes |
| `.png` | | | | | yes (8-bit, non-interlaced) |
| `.jpg` / `.jpeg` | | | | | yes (baseline) |
| `.svg` | | | | | partial (rasterise) |
| `.md` / `.txt` | yes | | | | |
| `.docx` | yes | | | | |
| `.pdf` | partial read / yes write | | | | |
| `.csv` | | yes | | | |
| `.xlsx` | | yes | | | |
| `.pptx` | | | yes | | |
| `.mp4` (MJPEG) | | | yes write / own-file read | | |
| `.khon` (native project) | | | | yes | |
| `.wav` (PCM) | | | | yes | |
| `.mp3` | | | | inspect only | |

Shared low-level layers: deflate/inflate (stored, fixed and dynamic Huffman), ZIP (store + deflate), XML parser/writer, JSON/INI serialisers, CRC32/Adler-32, base64, RGBA image model, 5x7 bitmap font.

## Per-app status

### Kesh (paint)
- **Works:** new 64x48 document, brush/erase/fill/line/rect tools, size 1-4, six colours, undo (6 steps), clear; open/save `.kesh` (layers kept), open/save `.png` (RGBA), save `.jpg`, open `.jpg`/`.png`/`.svg`; capability dialog before every save.
- **Stubs:** canvas is a coarse 12x8 colour-cell preview because the GUI has no pixel blit; multiple layers exist in the file model but the UI edits the top layer; images larger than 128x96 are downscaled to the editor limit.
- **Blocked:** interlaced PNG and progressive/arithmetic/CMYK JPEG are rejected with a message; SVG text, gradients, filters and CSS are ignored.

### Nevis (word processor)
- **Works:** four visible paragraphs at a time with scrolling, style cycle (normal, h1, h2, quote, bullet, code), add/delete paragraph, new document, word count; open/save `.md`, `.txt`, `.docx`, `.pdf`; PDF export with A4 pagination, wrapping, headings, quote bar and page breaks; PDF import extracts page text.
- **Stubs:** one window of four paragraphs; styles are paragraph-level only (no inline bold/italic, tables, images or lists numbering).
- **Blocked:** PDF text is ASCII (other characters become `?`); PDF import loses layout and images; DOCX tables/images/headers are dropped.

### Bechin (spreadsheet)
- **Works:** editable 4-column grid with six visible rows and scrolling, add row, new sheet, column sums (A-D) appended as a new row; open/save `.csv` and `.xlsx`; quoted CSV fields.
- **Stubs:** no formula evaluation (SUM adds a value), column width fixed at 4 columns, numeric cells are stored as text in the grid.
- **Blocked:** XLSX formulas, styles, charts, merged cells and extra sheets are dropped; only the first worksheet is read/written.

### Neshoon (presentations)
- **Works:** slide title and body lines, add/delete/navigate slides, text preview, new deck; open/save `.pptx`; export `.mp4` slideshow as Photo-JPEG (MJPEG) frames rendered with the built-in 5x7 font; open own `.mp4` (frames become read-only slides).
- **Stubs:** slides contain only a title and body lines; MP4 is one frame per slide at 1 fps; PPTX package has a minimal master/layout/theme (Office may show a repair prompt; not verified on Microsoft Office).
- **Blocked:** MP4 is **not H.264** and has no audio; PowerPoint images, shapes, notes, animations and themes are dropped; `.pptx` rendering fidelity of the exported layout is not verified in Office.

### Khoon (audio workstation)
- **Works:** project with tempo and tracks, add track, add/remove notes on the selected track, offline synth render (sine with envelope) to 16-bit PCM at 8000 Hz; save/open `.khon`; export `.wav`; import `.wav` as an audio track; inspect `.mp3` (frames, duration, rate, channels, tag text); MP3 export button shows the honest refusal dialog.
- **Stubs:** notes are appended sequentially (no piano-roll editing or note editing), playback is replaced by offline render, WAV export stops at the OB file limit (about 2 seconds at 8 kHz), audio clips are not resampled on import (played at the project rate).
- **Blocked:** no audio output device is exposed to LuaJIT on OpenBerlyx; MP3 encoding and MP3-to-PCM decoding are not implemented and are refused; `.mp3` is never written.

See `PLATFORM_NOTES.md`, `PLATFORM_GAPS.md` and `FORMAT_GAPS.md` for the full lists.
