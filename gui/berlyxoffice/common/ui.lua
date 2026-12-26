-- ui.lua - shared chrome and helpers for the BerlyxOffice apps on the
-- OpenBerlyx GUI toolkit (gui/ob.lua). All widgets come from the global `ui`.
-- Limits we design for: 512 draw commands per frame, 119 bytes per text
-- command, no timers, no clipboard, no native file dialogs.
local fs = require('fs')
local format = require('format')
local M = {}

M.K = {ENTER = 13, BACK = 8, ESC = 27, LEFT = 256, RIGHT = 257, UP = 258, DOWN = 259,
  DEL = 260, SAVE = 261, PAGE_UP = 262, PAGE_DOWN = 263}

-- Window/panel title as required by the suite branding.
function M.title(app, docname)
  return app .. ' - ' .. (docname and docname ~= '' and docname or 'Untitled') .. ' - BerlyxOffice'
end

-- Shorten a string to at most n bytes without splitting a UTF-8 sequence.
function M.cut(s, n)
  s = tostring(s or '')
  if #s <= n then return s end
  local k = n
  while k > 0 and s:byte(k + 1) and s:byte(k + 1) >= 128 and s:byte(k + 1) < 192 do k = k - 1 end
  return s:sub(1, k) .. '...'
end

-- The modal message area used by every app. `open(title, text, on_confirm)`
-- shows a confirm dialog when on_confirm is given, otherwise an OK notice.
-- The dialog has a fixed height so the layout does not jump.
function M.dialog()
  local title = ui.label{text = '', style = ui.bold}
  local msg = ui.label{text = '', style = ui.normal}
  local ok = ui.button{text = 'OK', primary = true, width = 110, height = 34}
  local cancel = ui.button{text = 'Cancel', width = 110, height = 34}
  local actions = ui.row{height = 34, gap = 8, ui.space{}, cancel, ok}
  local d = ui.column{height = 150, pad = 14, gap = 6, bg = 'fill', radius = 12, hidden = true,
    title, msg, actions}
  local confirm_fn
  function d:open(t, text, on_confirm)
    title.text = M.cut(t or 'Notice', 80)
    msg.text = M.cut((text or ''):gsub('%s+', ' '), 110)
    confirm_fn = on_confirm
    cancel:show(on_confirm ~= nil)
    ok.text = on_confirm and 'Continue' or 'OK'
    d:show(true)
    d.pending = text or ''
  end
  function d:close() d:show(false); confirm_fn = nil end
  ok:on('clicked', function()
    local fn = confirm_fn
    d:close()
    if fn then fn() end
  end)
  cancel:on('clicked', function() d:close() end)
  return d
end

-- Pre-save capability check: fills the dialog with the capability text.
-- Returns true when the app should show the dialog (always true: the
-- capability report is shown before every save).
function M.presave(dlg, caps, ext, filename, do_write)
  local ok, notice = format.pre_save(caps, ext)
  if not ok then
    dlg:open('Cannot save .' .. ext, notice or ('Saving .' .. ext .. ' is not supported'))
    return false
  end
  local cap = format.find(caps, ext)
  local text = format.describe(cap)
  if notice then text = notice end
  if filename and filename ~= '' then text = filename .. ': ' .. text end
  dlg:open('Save .' .. ext, text, do_write)
  return true
end

-- Create the standard file path bar: entry + Open button. Apps add their own
-- save buttons after it. `on_open(path)` gets the trimmed text.
function M.filebar(on_open, default_path)
  local path = ui.entry{text = default_path or '/Home/Documents/Untitled', hint = '/Home/Documents/file.ext',
    grow = 1, height = 38}
  local openb = ui.button{text = 'Open', width = 86, height = 38}
  local row = ui.row{height = 38, gap = 8, path, openb}
  openb:on('clicked', function()
    if on_open then on_open((path.text:gsub('^%s+', ''):gsub('%s+$', ''))) end
  end)
  path:on('activate', function(_, t) if on_open then on_open(t) end end)
  return row, path
end

-- Save text/data to a path with atomic write, returning true or nil, err.
function M.save_file(path, data)
  if not path or path == '' then return nil, 'Enter a file path first' end
  local ok, warn = fs.write_atomic(path, data)
  if not ok then return nil, warn end
  return true, warn
end

local IMAGES = {png = true, jpg = true, jpeg = true, svg = true}
local LIBRARY = {kesh = true}
local OFFICE = {md = true, txt = true, docx = true, pdf = true, csv = true, xlsx = true,
  pptx = true, khon = true, wav = true, mp3 = true, mp4 = true}

-- Run an app module standalone in its own window.
function M.run_app(mod, name)
  if type(ui) ~= 'table' then
    io.stderr:write('BerlyxOffice needs the OpenBerlyx GUI host: gui ' .. tostring(name) .. '.lua\n')
    os.exit(1)
  end
  local root = ui.column{pad = 12, gap = 8, mod.build({open_app = function() end})}
  ui.run(root)
end

return M
