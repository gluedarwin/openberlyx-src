-- bechin.lua - Bechin spreadsheet.
-- Formats: .csv, .xlsx. Sheet model: {name, rows = {{cell, ...}}}; cells are
-- text or numbers. Supports simple column totals (SUM of numeric cells).
local fs = require('fs')
local U = require('ui')
local format = require('format')
local csv = require('csv')
local xlsx = require('xlsx')

local M = {}
M.NAME = 'Bechin'

M.caps = {
  {ext = 'csv', read = 'yes', write = 'yes', note = 'Comma separated text. Numbers are written as text; all cells plain.',
    drops = {'sheet name', 'cell types', 'styles'}},
  {ext = 'xlsx', read = 'yes', write = 'yes',
    note = 'First worksheet; inline strings and numbers. Reads shared strings, numbers and booleans.',
    drops = {'formulas (written as values)', 'styles', 'extra sheets', 'charts', 'merged cells'}},
}

local COLS, ROWS_VISIBLE = 4, 6

function M.new_sheet()
  local rows = {}
  for r = 1, 12 do
    rows[r] = {}
    for c = 1, COLS do rows[r][c] = '' end
  end
  rows[1][1] = 'A'; rows[1][2] = 'B'; rows[1][3] = 'C'; rows[1][4] = 'D'
  return {name = 'Sheet1', rows = rows}
end

function M.to_number(v)
  if type(v) == 'number' then return v end
  if type(v) ~= 'string' then return nil end
  local s = v:match('^%s*(.-)%s*$')
  if s == '' then return nil end
  return tonumber(s)
end

-- Sum numeric cells in column c over rows 1..maxrow.
function M.column_sum(sheet, c)
  local sum, count = 0, 0
  for r = 1, #sheet.rows do
    local n = M.to_number(sheet.rows[r][c])
    if n then sum = sum + n; count = count + 1 end
  end
  return sum, count
end

-- Normalise a sheet for saving: numeric-looking text stays text for CSV and
-- becomes a number for XLSX.
function M.encode(sheet, ext)
  ext = (ext or ''):lower()
  if ext == 'csv' then
    local rows = {}
    for r, row in ipairs(sheet.rows) do
      rows[r] = {}
      local any = false
      for c = 1, COLS do
        local v = row[c] or ''
        if v ~= '' then any = true end
        rows[r][c] = tostring(v)
      end
      if not any and r > 1 then rows[r] = nil end
    end
    return csv.encode(rows)
  elseif ext == 'xlsx' then
    local rows = {}
    for r, row in ipairs(sheet.rows) do
      rows[r] = {}
      for c = 1, COLS do
        local v = row[c] or ''
        if v ~= '' then
          local n = M.to_number(v)
          if n and tostring(v):match('^%s*%-?%d+%.?%d*%s*$') then rows[r][c] = n
          else rows[r][c] = tostring(v) end
        end
      end
    end
    return xlsx.encode({name = sheet.name or 'Sheet1', rows = rows})
  end
  return nil, 'Bechin cannot write .' .. ext
end

function M.decode(data, ext)
  ext = (ext or ''):lower()
  local sheet
  if ext == 'csv' then
    local r, err = csv.decode(data)
    if not r then return nil, err end
    sheet = {name = 'Sheet1', rows = {}}
    for i, row in ipairs(r.rows) do
      sheet.rows[i] = {}
      for c = 1, math.max(COLS, #row) do sheet.rows[i][c] = row[c] or '' end
    end
  elseif ext == 'xlsx' then
    local r, err = xlsx.decode(data)
    if not r then return nil, err end
    sheet = {name = r.name or 'Sheet1', rows = {}}
    for i, row in ipairs(r.rows) do
      sheet.rows[i] = {}
      for c = 1, math.max(COLS, #row) do sheet.rows[i][c] = row[c] == nil and '' or row[c] end
    end
  else
    return nil, 'Bechin cannot open .' .. ext
  end
  for r = 1, math.max(12, #sheet.rows) do
    sheet.rows[r] = sheet.rows[r] or {}
    for c = 1, COLS do if sheet.rows[r][c] == nil then sheet.rows[r][c] = '' end end
  end
  return sheet
end

local COLNAMES = {'A', 'B', 'C', 'D'}

-- ---------------------------------------------------------------------------
-- GUI
-- ---------------------------------------------------------------------------
function M.build(host)
  local state = {sheet = M.new_sheet(), path = '/Home/Documents/Untitled.xlsx', name = 'Untitled', start = 2}
  local sheet = state.sheet
  local title = ui.label{text = U.title('Bechin', state.name), style = ui.title, grow = 1}
  local dlg = U.dialog()
  local status = ui.label{text = '', style = ui.mono, height = 20}

  local gridrows = {}
  local function mkrows()
    for r = 1, ROWS_VISIBLE do
      local row = ui.row{height = 34, gap = 4}
      row.cells = {}
      row.num = ui.label{text = '', width = 26, height = 34, align = 'right', style = ui.mono}
      row[#row + 1] = row.num
      for c = 1, COLS do
        local e = ui.entry{grow = 1, height = 34, limit = 40}
        row.cells[c] = e
        row[#row + 1] = e
      end
      gridrows[r] = row
    end
  end
  mkrows()

  local function sync()
    for i = 1, ROWS_VISIBLE do
      local row = gridrows[i]
      local r = state.start + i - 1
      if sheet.rows[r] then
        row:show(true)
        row.num.text = tostring(r)
        for c = 1, COLS do row.cells[c].text = tostring(sheet.rows[r][c] or '') end
      else
        row:show(false)
      end
    end
  end

  local function pull()
    for i = 1, ROWS_VISIBLE do
      local row = gridrows[i]
      local r = state.start + i - 1
      if sheet.rows[r] then
        for c = 1, COLS do
          sheet.rows[r][c] = row.cells[c].text or ''
        end
      end
    end
  end

  local function refresh()
    title.text = U.title('Bechin', state.name)
    sync()
    local maxstart = math.max(2, #sheet.rows - ROWS_VISIBLE + 2)
    status.text = string.format('rows %d-%d of %d   A1..D%d', state.start,
      math.min(state.start + ROWS_VISIBLE - 1, #sheet.rows), #sheet.rows, #sheet.rows)
  end

  local filebar, path
  filebar, path = U.filebar(function(p)
    local data, err = fs.read(p)
    if not data then dlg:open('Open failed', err); return end
    local s, serr = M.decode(data, fs.ext(p))
    if not s then dlg:open('Cannot open file', serr); return end
    state.sheet = s; sheet = s; state.name = fs.strip_ext(p); state.start = 2; path.text = p
    refresh()
    dlg:open('Opened', fs.basename(p) .. ': ' .. #sheet.rows .. ' rows')
  end, state.path)

  local function save_to(ext)
    pull()
    local p = path.text:gsub('%.[^.]*$', '') .. '.' .. ext
    local ok, notice = format.pre_save(M.caps, ext)
    if not ok then dlg:open('Cannot save .' .. ext, notice); return end
    local data, err = M.encode(sheet, ext)
    if not data then dlg:open('Cannot save .' .. ext, err); return end
    U.presave(dlg, M.caps, ext, fs.basename(p) .. ' (' .. #data .. ' bytes)', function()
      local written, wmsg = U.save_file(p, data)
      if not written then dlg:open('Save failed', wmsg); return end
      path.text = p
      dlg:open('Saved', wmsg or (fs.basename(p) .. ' written (' .. #data .. ' bytes)'))
    end)
  end

  local function mk(text, fn, opts)
    local b = ui.button{text = text, height = 32, radius = 8}
    if opts then for k, v in pairs(opts) do b[k] = v end end
    b:on('clicked', fn)
    return b
  end

  local savecsv = mk('Save .csv', function() save_to('csv') end)
  local savexlsx = mk('Save .xlsx', function() save_to('xlsx') end, {primary = true})
  local prevb = mk('<', function() state.start = math.max(2, state.start - ROWS_VISIBLE); refresh() end, {width = 34})
  local nextb = mk('>', function() state.start = state.start + ROWS_VISIBLE; refresh() end, {width = 34})
  local addb = mk('+Row', function()
    pull()
    local r = #sheet.rows + 1
    sheet.rows[r] = {}
    for c = 1, COLS do sheet.rows[r][c] = '' end
    state.start = math.max(2, r - ROWS_VISIBLE + 2)
    refresh()
  end)
  local newb = mk('New', function()
    dlg:open('New sheet', 'Clear all cells and start a new sheet?', function()
      state.sheet = M.new_sheet(); sheet = state.sheet; state.start = 2; state.name = 'Untitled'
      refresh()
    end)
  end)
  local sumbtns = {}
  for c = 1, COLS do
    local cc = c
    sumbtns[c] = mk('Sum ' .. COLNAMES[c], function()
      pull()
      local sum, count = M.column_sum(sheet, cc)
      local r = #sheet.rows + 1
      sheet.rows[r] = {}
      for k = 1, COLS do sheet.rows[r][k] = '' end
      sheet.rows[r][cc] = string.format('%.10g', sum)
      sheet.rows[r][1] = (cc == 1) and ('Sum ' .. COLNAMES[cc]) or sheet.rows[r][1]
      state.start = math.max(2, r - ROWS_VISIBLE + 2)
      refresh()
      dlg:open('Sum ' .. COLNAMES[cc],
        string.format('Added row %d: %.10g from %d numeric cells in column %s.', r, sum, count, COLNAMES[cc]))
    end)
  end

  local header = ui.row{height = 26, gap = 4,
    ui.label{text = '', width = 26}, ui.label{text = '   A', grow = 1, style = ui.bold, align = 'center', height = 26},
    ui.label{text = 'B', grow = 1, style = ui.bold, align = 'center', height = 26},
    ui.label{text = 'C', grow = 1, style = ui.bold, align = 'center', height = 26},
    ui.label{text = 'D', grow = 1, style = ui.bold, align = 'center', height = 26}}
  local root = ui.column{gap = 6, grow = 1,
    ui.row{height = 34, title},
    filebar,
    ui.row{height = 34, gap = 6, savecsv, savexlsx, newb, addb, prevb, nextb},
    ui.row{height = 34, gap = 6, sumbtns[1], sumbtns[2], sumbtns[3], sumbtns[4]},
    header,
    gridrows[1], gridrows[2], gridrows[3], gridrows[4], gridrows[5], gridrows[6],
    ui.space{}, status, dlg}
  refresh()
  return root
end

M.run = function() U.run_app(M, 'bechin') end
return M
