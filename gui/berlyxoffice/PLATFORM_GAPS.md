# Platform gaps and fallbacks

Each gap in the OpenBerlyx platform, and what BerlyxOffice does instead.

| # | Gap | Fallback in BerlyxOffice |
| --- | --- | --- |
| 1 | LuaJIT FFI is disabled. | All code is pure Lua. `common/compat.lua` supplies a pure-Lua `bit` fallback when the native `bit` library is absent (host testing). |
| 2 | No audio device is exposed to LuaJIT or `gui`. | Khoon renders offline to PCM and exports WAV; playback is replaced by this render. The UI says so in the README and app status. |
| 3 | No timers or idle events; the window redraws only on events. | No animation loop, no blinking cursor, no auto-save timer. Canvas previews redraw on pointer/keyboard events. |
| 4 | 512 draw commands per frame. | Compact toolbars; Kesh's canvas preview is a 12x8 grid (about 100 boxes) instead of a full pixel view; dialogs and lists are limited to fixed rows. |
| 5 | Text commands hold at most 119 bytes; event text at most 12 bytes. | `ui.cut()` shortens labels; entries use `limit` (40-112 bytes); dialogs show the first 110 bytes of the capability text; long documents are edited in paragraph windows. |
| 6 | No clipboard. | Copy/paste is not implemented in any app. |
| 7 | No native file dialogs and no directory listing from `gui`. | Every app has a path entry plus Open/Save buttons. The user types the full path (for example `/Home/Documents/Notes.md`). |
| 8 | Storage is limited. | The suite checks the 2 MiB file limit before saving. Large documents also need free extended slots for temporary storage. |
| 9 | No image widget and no pixel blit in the GUI. | Kesh and Neshoon previews use labels and box grids. Raster work happens in the image model and is written to files. |
| 10 | Launcher integration | Open the BerlyxOffice card in the Store and select Install. |
| 11 | No accessible system font from Lua. | `common/font.lua` provides a 5x7 uppercase bitmap alphabet for rendered slide frames. Lowercase is rendered as uppercase in video frames only. |
| 12 | One process owns one window; scripts cannot open second windows or spawn processes. | All five apps live in one hub process and switch inside the same window; each app also runs alone in its own process. |
| 13 | Bundled scripts | The kernel exposes the suite at /usr/share/berlyxoffice. |
| 14 | `print` output is only visible on the host stdout (serial/console), not in the Terminal window after `gui` returns. | Self-tests print their result lines to stdout; the same scripts run on any host Lua for a visible log. |
| 15 | Icons are a fixed bitmap set (ids 0-28); Lua cannot draw new icons. | Apps use text buttons and colour swatches, and the hub uses the five app names; no procedural icons are drawn. |
