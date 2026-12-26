# BerlyxOffice application manager

BerlyxOffice is a separate manager. Each editor has its own process, window, project, history and unsaved-change prompt. You can close the manager and keep editing. Reopen it to focus or close running applications.

## OpenBerlyx

Install BerlyxOffice in the Store. Use **Install & open** beside the editor you want. Each app has a separate installation in /Ports, a launcher entry and a shelf icon. Use **Focus** to return to an editor or **Close** to ask it to quit. An edited project offers Save, Discard and Cancel. Remove is available when the app is closed. Removing the manager leaves installed editors and saved projects intact.

You can skip the manager. For example, run `ports install nevis`, then `ports run nevis`. The manager itself is `ports install office` and `ports run office`. Enter a project name without the extension. Projects save under Documents.

| Application | OB package | Desktop command | Source launch |
|---|---|---|---|
| Manager | office | BerlyxOffice | python -m office |
| Drawing | kesh | Kesh | python -m office.Kesh |
| Music sequencer | khoon | Khoon | python -m office.Khoon |
| Spreadsheet | chin | Chin | python -m office.Chin |
| Word processor | nevis | Nevis | python -m office.Nevis |
| Presentations | neshoon | Neshoon | python -m office.Neshoon |
| Web design | vizi | Vizi | python -m office.Vizi |

## Linux, macOS and Windows

Use Python 3.10+ with Tk. Run the source commands above from the repository root, or install all seven GUI commands in an active virtual environment using `python -m pip install .`. The wheel also installs all seven commands. The manager discovers local editors through temporary per-process directories. When multiple windows of one app are running, Focus selects one and Close all requests a normal quit in each. Use your package installer to uninstall the desktop package.

External format conversions are desktop-only. Install conversion libraries with `python -m pip install -r office/requirements.txt` and put FFmpeg on PATH for compressed audio and movies. The OB filesystem has a small per-file limit, so keep large media projects on a desktop.

The BO1 file starts with the ASCII string BO1, a space, the lowercase extension and LF. Each following line stores one UTF-8 key and value as lowercase hexadecimal separated by a space and terminated with LF. Empty values are allowed. A project contains no executable callbacks. Desktop saves sync a sibling temporary file before replacement. The OB shell closes and renames a sibling file. A rename does not guarantee durability if the machine loses power. Older suite files use different formats and cannot be migrated automatically.

## Milestones

| Stage | Built | Tested | Still missing |
|---|---|---|---|
| M0 | Six independent applications and a manager | Linux Tk and OB Store in QEMU | Windows and macOS validation, installers |
| M1 | Shared desktop model, rendering, native codec, undo and atomic saves | All six extensions, Unicode, bad files and replacement failure on Linux, OB Vizi record | Large media on OB, OB crash recovery |
| M2 | Kesh brush and bitmap layer | Stroke readback after SVG, PNG and JPEG | Arbitrary SVG, layers |
| M3 | Nevis plain text | Text extraction after DOCX, TXT, MD and PDF | Rich layout, non-ASCII PDF output |
| M4 | Chin grid | A1 through XLSX | Formula evaluation, types and formatting |
| M5 | Neshoon text slides | Two slides through PPTX, PDF, image archives and video stream probe | Slide object editing and movie import |
| M6 | Khoon step sequencer | PCM, compressed audio, MP4 stream and audio readback | Live playback, mixer, background video validation |
| M7 | Vizi text page and preview | Escaped markup, XHTML parsing and source readback | Visual layout tools and dynamic PHP |

Desktop tests require a display. From the source root run `PYTHONPATH=. python3 tests/office_core.py` , `PYTHONPATH=. python3 tests/office_desktop.py` and `PYTHONPATH=. python3 tests/office_manager.py`. Native tests require a built ISO and QEMU. Run `python3 tests/office_guest.py` and `python3 tests/fixpkg.py`. These are focused checks, not full interoperability certification.
