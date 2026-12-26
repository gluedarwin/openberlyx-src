# Platform notes: OpenBerlyx facts used by BerlyxOffice

These notes come from reading the OS source before writing the suite.

## Runtime

- Lua apps in the OS are run through the `gui` command: `gui FILE.lua` starts `build/obgui` (`gui/host.c`), which opens the GUI channel, loads `gui/ob.lua` as the global `ui`, then runs the given file with `luaL_loadfile`. There is no `arg` table and no command-line arguments inside the script. Entry files locate their folder with `debug.getinfo(1, 'S').source`.
- LuaJIT is built with `-DLUAJIT_DISABLE_FFI -DLUAJIT_NO_UNWIND` (`Makefile`). The `bit` library is present; FFI is not. Code is Lua 5.1 (LuaJIT 2.x) compatible: no `goto`, no `table.unpack` requirement (`compat.lua` provides `unpack`), integer arguments to `string.char` are floored.
- `print` writes to the host process stdout. Errors go to stderr. The GUI host loop (`ui.run`) blocks forever; a script that never calls `ui.run` returns and the host exits.
- No `luajit` binary or `make` on the development host used for testing; the self-tests were run with host Lua 5.4 using the pure-Lua `bit` fallback in `common/compat.lua`. The code avoids 5.2+ syntax.

## GUI toolkit (`gui/ob.lua`)

- Widgets: `ui.row`, `ui.column` (containers), `ui.label`, `ui.button`, `ui.entry`, `ui.toggle`, `ui.slider`, `ui.progress`, `ui.icon`, `ui.space`, `ui.canvas`. Containers take `pad`, `gap`, `bg`, `radius`; children take `width`, `height` or `grow`.
- Methods: `on(name, fn)`, `show(visible)`, `add`, `remove`, `focus`. Events: `configure` on the root, `clicked`, `changed`, `activate`, `key(code, text)`, `pointer(kind, x, y)` (2 press, 3 drag, 4 release) on the pressed widget/canvas, `render(theme)` on canvases, `scroll(delta)`.
- Canvas drawing calls: `ui.box(x, y, w, h, color, radius)`, `ui.text(x, y, w, h, color, style, text, align)`, `ui.measure(text, style)`. Styles: `ui.normal`, `ui.bold`, `ui.body`, `ui.title`, `ui.mono`. Theme keys: `ink`, `muted`, `fill`, `edge`, `panel`, `faint`, `track`, `danger`, `accent`.
- Hard limits: 512 draw commands per frame (`MAX_DRAW`); 119 bytes per text command; 12 bytes per event text. Icons are a fixed set (ids 0-28). Key codes: ENTER 13, BACK 8, ESC 27, LEFT 256, RIGHT 257, UP 258, DOWN 259, DEL 260, SAVE 261, PAGE_UP 262, PAGE_DOWN 263.
- The window is redrawn on every event; there are no timers, no idle ticks and no animation loop.
- There is no clipboard, no native file dialog, no image widget and no pixel blit. A canvas draws boxes and text only.
- The GUI text renderer draws from the desktop font; Lua code cannot measure or draw arbitrary fonts into images, so the suite carries its own 5x7 bitmap font (`common/font.lua`).

## Filesystem

- User tree: `/Home`, `/Home/Documents`, `/Home/Downloads`, `/Ports` (`filesystem/store.c`, `kernel/native.h`). Lua `io.open` accepts full paths such as `/Home/Documents/Notes.md`.
- Extended slots support files up to 2 MiB. The suite reserves one byte below this limit.
- `os.rename` is supported (rename syscall 82 in `abi/files.c`), so saves use temporary file + rename; `common/fs.lua` falls back to a direct write if rename is refused.
- The user tree starts empty and persists only on an installed disk image; files in the source tree are not visible inside the running OS until copied into a user folder or included in the disk image.
- `io.popen` is not assumed: `fs.list` is best-effort and is not used by the UI.

## Audio

- The kernel has an AC'97 driver and `/dev/dsp` (48 kHz stereo s16le) plus a `beep` command (`drivers/audio.c`, `shell/native.c`), but no LuaJIT binding or `gui` API exposes audio playback. BerlyxOffice therefore renders audio offline only.

## Launcher and store

- The OS launcher lists the seven port apps embedded at build time from `gui/apps/*.lua` via `tools/ports.py` and `desktop/ports.c`. There is no file-based app catalog, so BerlyxOffice is launched through the `gui` command from Terminal; the hub (`launch.lua`) switches between its five apps inside one process and one window, because one obgui process owns one window and scripts do not spawn processes.
