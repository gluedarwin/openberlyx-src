# BerlyxOffice

Run `python3 -m office` from the repository root with Python 3.10 or newer and Tk. Append Kesh, Nevis, Chin, Neshoon, Khoon or Vizi to open that workspace directly. You can run each in a separate process. On Windows use `py -m office`. Desktop file conversions are optional. Install them with `python3 -m pip install -r office/requirements.txt` in a virtual environment. Install FFmpeg on PATH for compressed audio, background video and movie output.

On OpenBerlyx install BerlyxOffice in the Store or run `ports install office` followed by `ports run office`. Use the name field without an extension. The system writes to Documents. Save each tab before closing. The OB shell implements a subset of editing and the native project codec. External conversion is desktop-only. The OB filesystem has a small per-file limit, so keep projects containing media on a desktop.

The BO1 file starts with the ASCII string BO1, a space, the lowercase extension and LF. Each following line stores one UTF-8 key and value as lowercase hexadecimal separated by a space and terminated with LF. Empty values are allowed. A project contains no executable callbacks. Desktop saves sync a sibling temporary file before replacement. The OB shell closes and renames a sibling file. A rename does not guarantee durability if the machine loses power. Older suite files use different formats and cannot be migrated automatically.

## Milestones

| Stage | Built | Tested | Still missing |
|---|---|---|---|
| M0 | Six workspace shell and separate desktop entry points | Linux Tk and OB Store in QEMU | Windows and macOS validation, installers |
| M1 | Shared desktop model, rendering, native codec, undo and atomic saves | All six extensions, Unicode, bad files and replacement failure on Linux, OB Vizi record | Large media on OB, OB crash recovery |
| M2 | Kesh brush and bitmap layer | Stroke readback after SVG, PNG and JPEG | Arbitrary SVG, layers |
| M3 | Nevis plain text | Text extraction after DOCX, TXT, MD and PDF | Rich layout, non-ASCII PDF output |
| M4 | Chin grid | A1 through XLSX | Formula evaluation, types and formatting |
| M5 | Neshoon text slides | Two slides through PPTX, PDF, image archives and video stream probe | Slide object editing and movie import |
| M6 | Khoon step sequencer | PCM, compressed audio, MP4 stream and audio readback | Live playback, mixer, background video validation |
| M7 | Vizi text page and preview | Escaped markup, XHTML parsing and source readback | Visual layout tools and dynamic PHP |

Desktop tests require a display. From the source root run `PYTHONPATH=. python3 tests/office_core.py` and `PYTHONPATH=. python3 tests/office_desktop.py`. Native tests require a built ISO and QEMU. Run `python3 tests/office_guest.py` and `python3 tests/fixpkg.py`. These are focused checks, not full interoperability certification.
