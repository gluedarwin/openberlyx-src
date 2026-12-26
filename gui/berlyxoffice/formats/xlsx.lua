-- xlsx.lua - Excel Workbook (.xlsx) reader/writer on our ZIP+XML layer.
-- One worksheet, inline strings and numbers. Formulas, styles, merged cells
-- and multiple sheets are not written (see FORMAT GAPS); on read the first
-- worksheet is loaded, shared strings and numeric cells are understood.
local zip = require('zip')
local xml = require('xml')
local M = {}

local function esc(s)
  return (tostring(s):gsub('&', '&amp;'):gsub('<', '&lt;'):gsub('>', '&gt;'))
end

local CT = [[<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/xl/workbook.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"/><Override PartName="/xl/worksheets/sheet1.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/></Types>]]
local RELS = [[<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="xl/workbook.xml"/></Relationships>]]
local WBRELS = [[<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="worksheets/sheet1.xml"/></Relationships>]]

local function colname(c)
  local s = ''
  while c > 0 do
    local r = (c - 1) % 26
    s = string.char(65 + r) .. s
    c = math.floor((c - 1) / 26)
  end
  return s
end

-- sheet = {name=, rows = {{cell, ...}, ...}}; cell = string or number
function M.encode(sheet)
  local name = esc(sheet.name or 'Sheet1'):sub(1, 31)
  local wb = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
    .. '<workbook xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main" '
    .. 'xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">'
    .. '<sheets><sheet name="' .. name .. '" sheetId="1" r:id="rId1"/></sheets></workbook>'
  local out = {'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n',
    '<worksheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><sheetData>'}
  for r, row in ipairs(sheet.rows or {}) do
    out[#out + 1] = '<row r="' .. r .. '">'
    for c, cell in ipairs(row) do
      if cell ~= nil and cell ~= false and cell ~= '' then
        local ref = colname(c) .. r
        if type(cell) == 'number' then
          out[#out + 1] = '<c r="' .. ref .. '"><v>' .. string.format('%.15g', cell) .. '</v></c>'
        else
          out[#out + 1] = '<c r="' .. ref .. '" t="inlineStr"><is><t xml:space="preserve">' .. esc(cell) .. '</t></is></c>'
        end
      end
    end
    out[#out + 1] = '</row>'
  end
  out[#out + 1] = '</sheetData></worksheet>'
  return zip.build({
    {name = '[Content_Types].xml', data = CT, store = true},
    {name = '_rels/.rels', data = RELS, store = true},
    {name = 'xl/workbook.xml', data = wb, store = true},
    {name = 'xl/_rels/workbook.xml.rels', data = WBRELS, store = true},
    {name = 'xl/worksheets/sheet1.xml', data = table.concat(out)},
  })
end

local function colindex(ref)
  local letters = ref:match('^([A-Za-z]+)')
  if not letters then return 1 end
  local n = 0
  for i = 1, #letters do n = n * 26 + (letters:byte(i) - 64) end
  return n
end

function M.decode(data)
  local z, err = zip.parse(data)
  if not z then return nil, 'Not an Excel workbook: ' .. tostring(err) end
  local sheetfile = z.files['xl/worksheets/sheet1.xml']
  if not sheetfile then
    -- locate first sheet under xl/worksheets/
    for name, f in pairs(z.files) do
      if name:match('^xl/worksheets/sheet%d+%.xml$') then sheetfile = f; break end
    end
  end
  if not sheetfile then return nil, 'Workbook has no worksheet' end
  local dom, xerr = xml.parse(sheetfile.data)
  if not dom then return nil, 'Worksheet XML is damaged: ' .. tostring(xerr) end
  -- shared strings
  local shared = {}
  local ss = z.files['xl/sharedStrings.xml']
  if ss then
    local sdom = xml.parse(ss.data)
    if sdom then
      for _, si in ipairs(xml.children(sdom, 'si')) do
        shared[#shared + 1] = xml.text(si)
      end
    end
  end
  local rows = {}
  local maxr, maxc = 0, 0
  for _, row in ipairs(xml.find(dom, 'row')) do
    local rnum = tonumber(xml.attr(row, 'r')) or (#rows + 1)
    local rowdata = {}
    local auto = 0
    for _, c in ipairs(xml.children(row, 'c')) do
      auto = auto + 1
      local ref = xml.attr(c, 'r')
      local ci = ref and colindex(ref) or auto
      local t = xml.attr(c, 't') or 'n'
      local val
      if t == 'inlineStr' then
        local is = xml.child(c, 'is')
        val = is and xml.text(is) or ''
      elseif t == 's' then
        local v = xml.child(c, 'v')
        local idx = v and tonumber(xml.text(v)) or 0
        val = shared[idx + 1] or ''
      elseif t == 'str' then
        local v = xml.child(c, 'v')
        val = v and xml.text(v) or ''
      elseif t == 'b' then
        local v = xml.child(c, 'v')
        val = (v and xml.text(v) == '1') and 'TRUE' or 'FALSE'
      else
        local v = xml.child(c, 'v')
        if v then
          local n = tonumber(xml.text(v))
          val = n or xml.text(v)
        end
      end
      if val ~= nil then
        rowdata[ci] = val
        if ci > maxc then maxc = ci end
      end
    end
    if rnum > maxr then maxr = rnum end
    rows[rnum] = rows[rnum] or {}
    for k, v in pairs(rowdata) do rows[rnum][k] = v end
  end
  for r = 1, maxr do rows[r] = rows[r] or {} end
  for r = 1, maxr do for c = 1, maxc do if rows[r][c] == nil then rows[r][c] = '' end end end
  local name = 'Sheet1'
  local wb = z.files['xl/workbook.xml']
  if wb then
    local wdom = xml.parse(wb.data)
    if wdom then
      local s = xml.find(wdom, 'sheet')[1]
      if s then name = xml.attr(s, 'name') or name end
    end
  end
  return {name = name, rows = rows}
end

return M
