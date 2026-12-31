# OpenBerlyx port notes

## Integrated package

The OBports build adds automatic continuation requests during startup. The dedicated BerlyxOffice client runs in bounded kernel time slices and queues user input while rendering. Its launcher and Store entry use the same installation receipt as the CLI. The outer close control sends event 7 so the application can process unsaved documents. The current build uses a pinned package manifest and the guest HTTPS stack. See [installation](../README.md#install-on-openberlyx).

The remaining notes describe the standalone upstream port and its earlier test environment. In particular, its generic client timeout and manual installation workflow apply to that environment.

## Implementation

The target is the x86-64 user ABI at [openberlyx-src 31ec0b6](https://github.com/gluedarwin/openberlyx-src/tree/31ec0b60c213214c425e1d49f05132ef897c3a8b). The Rust target name contains `linux` because this ABI accepts musl user programs. The application runs inside the guest. No Linux VM, remote desktop, browser, host editing service or additional OS driver is involved.

The default workspace member is [openberlyx](../openberlyx/Cargo.toml). Its binary starts in [berlyx.rs](../crates/apex-app/src/berlyx.rs) and uses the same view modules, models and file readers across all six editors. The old desktop and Android targets stay in the tree for source provenance. Build the OpenBerlyx member with the root Makefile. Do not use `--all-features` because the enterprise source is unavailable.

| Component | Implementation and limits |
| --- | --- |
| Window | The stock `gui` command creates a compositor client through `/bin/obgui`. A small Lua entry loads the native module and transfers control to the same Rust binary used by the CLI. The guest creates the outer window with its generic script title. |
| Display | [ob/mod.rs](../crates/apex-app/src/ob/mod.rs) implements the app callbacks, input events and the OpenBerlyx `OB_PRESENT` channel. [paint.rs](../crates/apex-app/src/ob/paint.rs) translates egui output to the OS drawing commands. |
| File dialogs | The in-window [file selector](../crates/apex-app/src/ob/picker.rs) supports directories, multiple files, suggested extensions and replacement confirmation. The guest filesystem and user permissions govern access. |
| Clipboard | The private clipboard carries text, HTML, RTF, images and native spreadsheet and document formats between tabs. Opening a URL places it on the private clipboard. |
| Jobs | The OS lacks the desktop threading model. Finite jobs run cooperatively after UI updates. Interactive macro prompts can suspend and resume on the same thread. PDF rendering uses the built-in engine. |
| Terminal | [obterm.rs](../crates/apex-tui/src/obterm.rs) uses termios, the terminal dimensions and cursor-position sequences to paint changed rows. The grid is limited to 80 columns and up to 20 rows. |
| Settings | The normal guest profile lives under `/Home/.config/berlyxoffice`. The installer owns the files in its package receipt. It leaves user settings and documents outside the package. |

The OS sources most relevant to application development are [the display contract](https://github.com/gluedarwin/openberlyx-src/blob/31ec0b60c213214c425e1d49f05132ef897c3a8b/gui/channel.h), [the compositor client](https://github.com/gluedarwin/openberlyx-src/blob/31ec0b60c213214c425e1d49f05132ef897c3a8b/abi/gui.c), [the executable loader](https://github.com/gluedarwin/openberlyx-src/blob/31ec0b60c213214c425e1d49f05132ef897c3a8b/abi/loader.c), [the terminal implementation](https://github.com/gluedarwin/openberlyx-src/blob/31ec0b60c213214c425e1d49f05132ef897c3a8b/abi/tty.c) and [the package manager](https://github.com/gluedarwin/openberlyx-src/blob/31ec0b60c213214c425e1d49f05132ef897c3a8b/fix/native.py).

## What the port includes

| Area | Public source carried into this build | Important limits |
| --- | --- | --- |
| Documents | Editing, tables, styles, review, templates, fields, mail merge and export | Page layout depends on installed fonts. External mail and print services are unavailable on a stock guest. |
| Spreadsheets | Formula evaluation, formats, charts, filters, pivots, data import, VBA code and recalculation | Network connectors and large models depend on guest APIs and memory. External database servers have not been tested. |
| Presentations | Slide editor, objects, themes, slide layouts, speaker tools and exports | The stock display has no general bitmap primitive or continuous repaint clock for this client. Media playback and timed animation are limited. |
| Databases | SQLite-backed local database editor, queries, tables and forms | File size limits also apply to database journals and temporary files. |
| Notebooks | Notebook, page and board views, including native notebook creation | Thumbnails, pen input and attached media have reduced support. |
| PDF | Built-in reader, page operations, export and signature code | Screen previews are approximate. Hardware certificate stores and online verification services have not been validated. |
| Shared tools | Language resources, dictionary lookup, user templates, formula help, diagnostics, CLI and terminal interface | Install compatible dictionaries separately under `/Home/.local/share/hunspell`. Unsupported desktop services may report errors. |

The public 1.1.0 code predates the newer browser service and changes to its file management and language support. The separately licensed business tools, including the business automation API, are absent upstream in this edition. See [the original feature list](../UPSTREAM.md#features) for historical context. Entries above identify code included in the port. They do not certify each tool in the guest.

## Known limitations

* A window can submit at most 512 commands per event. The renderer prioritizes labels, controls and recent dialogs, approximates some paths with boxes, samples raster images into small blocks and may omit detail on dense pages. Font metrics and Unicode coverage differ from egui. Export uses the original format writers.
* When software emulation is slow, `make run-vm` runs QEMU with `-icount shift=0,sleep=off`. This bases guest time on executed instructions, so slow host scheduling has less impact on the compositor. The operating system and disk contents stay the same. Set `OB_ICOUNT=1` for this mode in the guest test. The test defaults to ordinary timing.
* Only user input or a desktop configuration event resumes a suspended GUI client. The compositor gives a client about 400 ms before requiring another yield. Loading pauses to request input on slower systems. Long edits, imports, jobs or expensive repaints can still trigger the watchdog. Save often.
* Use the in-app quit action. The outer window close button and Terminal Escape can terminate an application immediately. The window has no desktop file associations, OS-wide clipboard, native multi-window support, background MCP listener, system printer integration or PCM playback adapter. The presence of upstream menu items does not guarantee that related OS services exist.
* The stock filesystem accepts files smaller than 2 MiB, with only 32 slots for large files. The program, documents, saves, temporary files and backups compete for those slots. The shared user memory pool is 224 MiB, and the main thread stack can grow to 8 MiB. Keep working documents small. An update temporarily needs room for two versions. On a full disk, back up your work before freeing space.
* The port is experimental. Use trusted inputs and keep macros disabled on files from untrusted sources. No compatibility, security or data-loss audit of the entire upstream suite was performed.

## Package structure

[pack.py](../package/pack.py) reads a fixed-address static x86-64 ELF, validates load addresses and segment permissions and compresses loadable regions in independent 256 KiB frames. Multiple frames fit into each guest file. [launch.c](../package/launch.c) builds two small musl entry points for the terminal and the compositor. The entry point maps the build's known regions without replacing existing mappings, unpacks the frames with the guest Zstandard library, sets final permissions and supplies the initial argument, environment and auxiliary vectors to musl.

On the first window frame, [slice.rs](../crates/apex-app/src/ob/slice.rs) checks elapsed time during setup and periodically at allocation points within the text layout libraries. When necessary it submits a small progress screen using stack storage. The user resumes the same client thread with a key or click. This polling is off for the CLI, probes and subsequent frames.

The generated recipe contains the expected byte length and SHA-256 digest of every package file. Copy it from a trusted build. The loopback transport uses HTTP over QEMU user networking. Integrity depends on the manifest delivered separately via the OB_ELF import. No host server is needed after installation.

The installer calls `publish` in the guest copy of `/usr/lib/fix.py`. It uses the package manager's conflict checks, staging, rollback, receipt and removal code. No files in the OS catalog, kernel or boot image are edited. The port depends on that manager interface and should be retested if it changes. The installed package identifier is `misc/berlyxoffice` and the version is `BerlyxOffice-1.1.0-ob1`.

## Verification

* [smoke.py](../tests/smoke.py) runs the linked executable on a compatible x86-64 host. It exercises real document and workbook conversions, recalculation, slides, PDF output, notebook creation and the first draw list for each of the six views. It also replays pointer and keyboard events through the window backend, enters spreadsheet data and saves a typed document to DOCX with the in-window picker. A draw list alone cannot establish that every control works in the guest.
* [terminal_test.py](../tests/terminal_test.py) uses a pseudo-terminal to check the file menu and restoration of cooked input mode.
* [layout_test.py](../tests/layout_test.py) compares all decoded bytes to the ELF program headers and corresponding file ranges.
* [package_test.py](../tests/package_test.py) runs the original manager against a temporary prefix. It checks file ownership, changed or truncated downloads, rollback after a failed rename, collisions and removal.
* [guest.py](../tests/guest.py) checks the generated recipe, registration, command execution and window startup in a stock, disposable OpenBerlyx guest. Set `OB_INTERACTIVE=1` to click the first document tile and check for display changes after typing on the harness's standard 1920 × 1080 desktop. This additional check assumes a fresh profile and the default layout.

### Observed results on 2026-12-31

The source built with Rust 1.101.0 for x86-64 musl. The host checks passed, including opening all six editor views, typing into a new document, saving through the file picker, reading the DOCX back and checking every loadable byte of the package against the linked program.

In a fresh OpenBerlyx test VM with QEMU instruction-count timing, the recipe installed the 17 package files. The package manager listed the receipt and ran the version command. The installed CLI returned 42 for `41+1`. The graphical check opened a new document and entered text. During an additional interactive check, the editor saved `/Home/Documents/Document 1.docx`, closed its tab and reopened it from the file picker. The saved word was visible on the reopened page. A new spreadsheet accepted 42 in A1 and moved the selection to A2 on Enter.

With ordinary QEMU software-emulation timing on this host, the same guest reached the home screen but timed out when opening a document. Use `make run-vm` for this reason. The other four editors were exercised in the host display test only. Persistent-disk upgrades, physical hardware and complete feature parity remain unverified.

## Changes to the GPL source

On 2026-12-30 the BerlyxOffice port added the target, ABI integration, guest packaging, documentation and tests. Changes in the shared application adapt worker scheduling, fonts, dialogs, clipboard, settings, branding, macro interaction, PDF rendering, media handling and terminal I/O. Original upstream code and its copyright notices remain with their authors. The 2026-12-31 changes add startup scheduling, bounded HTTP downloads, emulator timing support and file picker fixes. New port code is licensed under GPL-3.0-or-later.
