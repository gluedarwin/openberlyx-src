# BerlyxOffice implementation plan

M0 provides six independent editors and a separate process manager. The portable shell uses Python 3.10+ and Tk. OpenBerlyx hosts its shell with LuaJIT and its retained widgets. Neither shell imports an existing office engine.

M1 separates the UI-free project and bounded history in core.py from formats, storage and rendering. Projects use a versioned UTF-8 map. Both shells must preserve fields they do not edit. Writes use a sibling temporary file and a single rename. A failed parse must leave the current document intact.

M2 Kesh uses vector strokes. M3 Nevis uses text. M4 Chin uses sparse cells. M5 Neshoon uses ordered slides. M6 Khoon uses sequenced note events. M7 Vizi uses structured page elements. External formats belong in formats/ and require independent readback checks before being listed as supported. Per-app FEATURES.md files define the shipped scope. Never execute imported content.
