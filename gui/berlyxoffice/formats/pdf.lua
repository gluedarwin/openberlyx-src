-- pdf.lua - small PDF 1.4 writer and minimal reader (pure Lua).
-- Writer: page tree, content streams, standard Helvetica fonts, filled/
-- stroked paths and JPEG (DCTDecode) images. Text is WinAnsi/ASCII only;
-- non-ASCII characters are replaced with '?' (documented gap).
-- Reader: extracts page sizes, text strings and JPEG image presence from
-- uncompressed or FlateDecode content streams. No vector rendering.
local C = require('compat')
local deflate = require('deflate')
local M = {}

local function esc(s)
  return (s:gsub('[\\%(%)]', function(c) return '\\' .. c end))
end
local function ascii(s)
  -- Latin-1/UTF-8 bytes above 126 become '?'; PDF standard fonts here use
  -- WinAnsi so plain ASCII is the safe common subset.
  return (tostring(s or ''):gsub('[\r\n]', ' '):gsub('[\128-\255]', '?'))
end
local function num(v) return string.format('%.3f', v):gsub('%.?0+$', ''):gsub('%.$', '') end
local function rgb(c)
  c = c or {0, 0, 0}
  return num(c[1] / 255) .. ' ' .. num(c[2] / 255) .. ' ' .. num(c[3] / 255)
end

-- pages: list of {width=, height=, items={...}}
-- opts: {title=}
function M.encode(pages, opts)
  opts = opts or {}
  local objs = {} -- objs[n] = body string
  local function add(body) objs[#objs + 1] = body; return #objs end
  local font_reg = add('<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>')
  local font_bold = add('<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>')
  local font_mono = add('<< /Type /Font /Subtype /Type1 /BaseFont /Courier /Encoding /WinAnsiEncoding >>')
  local pages_id = add(nil) -- reserve
  local kids = {}
  local img_count = 0
  for _, page in ipairs(pages) do
    local w, h = page.width or 595.28, page.height or 841.89
    local content = {}
    local xobjs = {}
    for _, it in ipairs(page.items or {}) do
      if it.type == 'text' then
        local font = it.bold and 'F2' or (it.mono and 'F3' or 'F1')
        local size = it.size or 12
        content[#content + 1] = 'BT /' .. font .. ' ' .. num(size) .. ' Tf ' .. rgb(it.color) .. ' rg '
          .. num(it.x) .. ' ' .. num(h - it.y - size * 0.8) .. ' Td (' .. esc(ascii(it.text)) .. ') Tj ET'
      elseif it.type == 'line' then
        content[#content + 1] = 'q ' .. rgb(it.color) .. ' RG ' .. num(it.width or 1) .. ' w '
          .. num(it.x1) .. ' ' .. num(h - it.y1) .. ' m ' .. num(it.x2) .. ' ' .. num(h - it.y2) .. ' l S Q'
      elseif it.type == 'rect' then
        content[#content + 1] = 'q ' .. rgb(it.color) .. ' rg ' .. num(it.x) .. ' ' .. num(h - it.y - (it.h or 0))
          .. ' ' .. num(it.w) .. ' ' .. num(it.h) .. ' re f Q'
      elseif it.type == 'image' and it.jpeg then
        local jpeg = it.jpeg
        local iw, ih = 1, 1
        local comps = 3
        -- Read SOF0 for dimensions and component count.
        local p = 3
        while p < #jpeg do
          if jpeg:byte(p) == 0xFF then
            local m = jpeg:byte(p + 1)
            if m == 0xC0 or m == 0xC1 or m == 0xC2 then
              ih = jpeg:byte(p + 5) * 256 + jpeg:byte(p + 6)
              iw = jpeg:byte(p + 7) * 256 + jpeg:byte(p + 8)
              comps = jpeg:byte(p + 9)
              break
            end
            local len = jpeg:byte(p + 2) * 256 + jpeg:byte(p + 3)
            if len < 2 then break end
            p = p + 2 + len
          else p = p + 1 end
        end
        img_count = img_count + 1
        local name = 'Im' .. img_count
        local cs = comps == 1 and '/DeviceGray' or '/DeviceRGB'
        local iid = add('<< /Type /XObject /Subtype /Image /Width ' .. iw .. ' /Height ' .. ih
          .. ' /ColorSpace ' .. cs .. ' /BitsPerComponent 8 /Filter /DCTDecode /Length ' .. #jpeg
          .. ' >>\nstream\n' .. jpeg .. '\nendstream')
        xobjs[#xobjs + 1] = '/' .. name .. ' ' .. iid .. ' 0 R'
        content[#content + 1] = 'q ' .. num(it.w) .. ' 0 0 ' .. num(it.h) .. ' ' .. num(it.x) .. ' '
          .. num(h - it.y - it.h) .. ' cm /' .. name .. ' Do Q'
      end
    end
    local stream = table.concat(content, '\n')
    local cid = add('<< /Length ' .. #stream .. ' >>\nstream\n' .. stream .. '\nendstream')
    local resources = '<< /Font << /F1 ' .. font_reg .. ' 0 R /F2 ' .. font_bold .. ' 0 R /F3 '
      .. font_mono .. ' 0 R >>'
    if #xobjs > 0 then resources = resources .. ' /XObject << ' .. table.concat(xobjs, ' ') .. ' >>' end
    resources = resources .. ' >>'
    local pid = add('<< /Type /Page /Parent ' .. pages_id .. ' 0 R /MediaBox [0 0 ' .. num(w) .. ' ' .. num(h)
      .. '] /Resources ' .. resources .. ' /Contents ' .. cid .. ' 0 R >>')
    kids[#kids + 1] = pid .. ' 0 R'
  end
  objs[pages_id] = '<< /Type /Pages /Kids [' .. table.concat(kids, ' ') .. '] /Count ' .. #kids .. ' >>'
  local root_id = add('<< /Type /Catalog /Pages ' .. pages_id .. ' 0 R >>')
  local info_id = add('<< /Producer (BerlyxOffice) /Title (' .. esc(ascii(opts.title or 'Untitled')) .. ') >>')
  local out = {'%PDF-1.4\n%\226\227\207\211\n'}
  local offsets = {}
  for i = 1, #objs do
    offsets[i] = #table.concat(out)
    out[#out + 1] = i .. ' 0 obj\n' .. objs[i] .. '\nendobj\n'
  end
  local xref = #table.concat(out)
  out[#out + 1] = 'xref\n0 ' .. (#objs + 1) .. '\n0000000000 65535 f \n'
  for i = 1, #objs do
    out[#out + 1] = string.format('%010d 00000 n \n', offsets[i])
  end
  out[#out + 1] = 'trailer\n<< /Size ' .. (#objs + 1) .. ' /Root ' .. root_id .. ' 0 R /Info ' .. info_id
    .. ' 0 R >>\nstartxref\n' .. xref .. '\n%%EOF\n'
  return table.concat(out)
end

-- Decode PDF literal string escapes.
local function unesc(s)
  local out = {}
  local i = 1
  while i <= #s do
    local c = s:sub(i, i)
    if c == '\\' then
      local n = s:sub(i + 1, i + 1)
      if n == 'n' then out[#out + 1] = '\n'; i = i + 2
      elseif n == 'r' then out[#out + 1] = '\r'; i = i + 2
      elseif n == 't' then out[#out + 1] = '\t'; i = i + 2
      elseif n:match('%d') then
        local oct = s:match('^%d%d?%d?', i + 1)
        out[#out + 1] = string.char(tonumber(oct, 8) % 256)
        i = i + 1 + #oct
      elseif n == '\n' then i = i + 2
      else out[#out + 1] = n; i = i + 2 end
    else out[#out + 1] = c; i = i + 1 end
  end
  return table.concat(out)
end

-- Extract text from a content stream (Tj and TJ operators).
local function extract_text(content)
  local lines, cur = {}, {}
  local i, n = 1, #content
  local function flush() if #cur > 0 then lines[#lines + 1] = table.concat(cur); cur = {} end end
  while i <= n do
    local c = content:sub(i, i)
    if c == '(' then
      local depth, j, buf = 1, i + 1, {}
      while j <= n and depth > 0 do
        local ch = content:sub(j, j)
        if ch == '\\' then buf[#buf + 1] = content:sub(j, j + 1); j = j + 2
        elseif ch == '(' then depth = depth + 1; buf[#buf + 1] = ch; j = j + 1
        elseif ch == ')' then depth = depth - 1; if depth > 0 then buf[#buf + 1] = ch end; j = j + 1
        else buf[#buf + 1] = ch; j = j + 1 end
      end
      -- Look ahead for the operator
      local rest = content:sub(j, j + 3)
      local op = rest:match('^%s*(%a+)')
      local k = j
      while k <= n and content:sub(k, k):match('%s') do k = k + 1 end
      local word = content:sub(k, k + 1)
      if word == 'Tj' or word == 'Tj' then
        local t = unesc(table.concat(buf)):gsub('[\r\n]', ' ')
        cur[#cur + 1] = t
        i = k + 2
      elseif word == 'TJ' or word == "' " then
        local t = unesc(table.concat(buf)):gsub('[\r\n]', ' ')
        cur[#cur + 1] = t
        i = k + 1
      else
        i = j
      end
    elseif c == 'T' and content:sub(i, i + 2) == 'Td ' or content:sub(i, i + 1) == 'TD' or content:sub(i, i + 2) == 'T*' then
      flush()
      i = i + 1
    else i = i + 1 end
  end
  flush()
  return table.concat(lines, '\n')
end

function M.decode(data)
  if type(data) ~= 'string' or data:sub(1, 5) ~= '%PDF-' then return nil, 'Not a PDF file' end
  if not data:find('%%EOF', 1, true) then return nil, 'PDF file is truncated (no end marker)' end
  -- Collect indirect objects.
  local objs = {}
  local pos = 1
  while true do
    local s = data:find('(%d+)%s+(%d+)%s+obj', pos)
    if not s then break end
    local n, e = data:find('(%d+)%s+(%d+)%s+obj', pos)
    local id = tonumber(data:match('(%d+)%s+%d+%s+obj', s))
    local body_start = e + 1
    local body_end, stream_data
    local st = data:find('stream', body_start, true)
    local en = data:find('endobj', body_start, true)
    if st and (not en or st < en) then
      -- header part of the object includes a stream
      local hdr_end = st - 1
      local dict = data:sub(body_start, hdr_end)
      local sstart = st + 6
      if data:sub(sstart, sstart) == '\r' then sstart = sstart + 1 end
      if data:sub(sstart, sstart) == '\n' then sstart = sstart + 1 end
      local slen = tonumber(dict:match('/Length%s+(%d+)'))
      if slen then
        stream_data = data:sub(sstart, sstart + slen - 1)
        body_end = sstart + slen
      else
        local se = data:find('endstream', sstart, true) or #data
        stream_data = data:sub(sstart, se - 1)
        body_end = se
      end
      objs[id] = {dict = dict, stream = stream_data}
      local en2 = data:find('endobj', body_end, true)
      pos = (en2 or body_end) + 6
    else
      objs[id] = {dict = data:sub(body_start, (en or #data) - 1)}
      pos = (en or #data) + 6
    end
  end
  -- Page objects in file order.
  local ids = {}
  for id in pairs(objs) do ids[#ids + 1] = id end
  table.sort(ids)
  local pages = {}
  for _, id in ipairs(ids) do
    local o = objs[id]
    if not o.stream and o.dict:match('/Type%s*/Page[^s]') then
      local mb = o.dict:match('/MediaBox%s*%[([^%]]+)%]')
      local pw, ph = 595.28, 841.89
      if mb then
        local nums = {}
        for v in mb:gmatch('%-?[%d%.]+') do nums[#nums + 1] = tonumber(v) end
        if #nums >= 4 then pw, ph = nums[3] - nums[1], nums[4] - nums[2] end
      end
      local cid = tonumber(o.dict:match('/Contents%s+(%d+)%s+%d+%s+R'))
      local content = ''
      if cid and objs[cid] then
        local co = objs[cid]
        local raw = co.stream or ''
        if co.dict:match('/FlateDecode') then
          local inf = deflate.inflate_zlib(raw)
          raw = inf or ''
        end
        content = raw
      end
      local text = extract_text(content)
      local has_image = o.dict:find('/XObject') ~= nil
      pages[#pages + 1] = {width = pw, height = ph, text = text, has_image = has_image}
    end
  end
  if #pages == 0 then return nil, 'PDF file has no readable pages' end
  return {pages = pages, n = #pages}
end

function M.is_pdf(s) return type(s) == 'string' and s:sub(1, 5) == '%PDF-' end
return M
