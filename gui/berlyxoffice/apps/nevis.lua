-- nevis.lua - Nevis word processor.
-- Formats: .md, .txt, .docx, .pdf. Document model: ordered paragraphs with
-- a style name (normal, h1, h2, quote, bullet, code).
local fs = require('fs')
local U = require('ui')
local format = require('format')
local docfmt = require('doc')
local docx = require('docx')
local pdf = require('pdf')

local M = {}
M.NAME = 'Nevis'

M.caps = {
  {ext = 'md', read = 'yes', write = 'yes', note = 'Markdown subset: #, ##, >, -, indented code. Inline emphasis stays as text.'},
  {ext = 'txt', read = 'yes', write = 'yes', note = 'Plain text.', drops = {'paragraph styles'}},
  {ext = 'docx', read = 'yes', write = 'yes',
    note = 'WordprocessingML paragraphs and Heading1/2, Quote, bullet and code run font.',
    drops = {'tables', 'images', 'inline character formatting', 'headers/footers'}},
  {ext = 'pdf', read = 'partial', write = 'yes',
    note = 'Writes Helvetica text, rules and boxes. Reads page text only (no layout, no images, no vector drawing).',
    drops = {'editing layout on read', 'images on read', 'non-ASCII text (written as ?)'}},
}

local STYLES = {'normal', 'h1', 'h2', 'quote', 'bullet', 'code'}
local NEXT_STYLE = {normal = 'h1', h1 = 'h2', h2 = 'quote', quote = 'bullet', bullet = 'code', code = 'normal'}

function M.new_doc(title)
  return {title = title or 'Untitled', paragraphs = {{text = '', style = 'normal'}}}
end

local function wrap_line(text, maxchars)
  local out = {}
  local cur = ''
  for word in tostring(text):gmatch('%S+') do
    if cur == '' then cur = word
    elseif #cur + 1 + #word <= maxchars then cur = cur .. ' ' .. word
    else out[#out + 1] = cur; cur = word end
  end
  if #cur > 0 or #out == 0 then out[#out + 1] = cur end
  return out
end

-- Lay paragraphs out on A4 pages. Returns list of {width, height, items}.
function M.paginate(doc)
  local PW, PH = 595.28, 841.89
  local left, right, top, bottom = 72, 72, 72, 64
  local pages, page, y = {}, nil, 0
  local function newpage()
    page = {width = PW, height = PH, items = {}}
    pages[#pages + 1] = page
    y = top
  end
  newpage()
  local function place(style, line)
    local size = (style == 'h1' and 20) or (style == 'h2' and 15) or (style == 'code' and 9) or 11
    local lh = math.floor(size * 1.35 + 0.5)
    if y + lh > PH - bottom then newpage() end
    local item = {type = 'text', x = left, y = y, size = size, text = line,
      bold = (style == 'h1' or style == 'h2'), mono = (style == 'code')}
    if style == 'h1' then item.color = {0.08, 0.14, 0.22} end
    if style == 'quote' then item.color = {0.32, 0.39, 0.50} end
    if style == 'quote' then item.x = left + 18 end
    if style == 'bullet' then item.x = left + 14 end
    if style == 'code' then item.color = {0.18, 0.25, 0.16} end
    page.items[#page.items + 1] = item
    -- Accent bar for headings and quotes.
    if style == 'h1' or style == 'h2' then
      page.items[#page.items + 1] = {type = 'line', x1 = left, y1 = y + lh - 4, x2 = PW - right,
        y2 = y + lh - 4, width = 1, color = {0.80, 0.87, 0.94}}
    elseif style == 'quote' then
      page.items[#page.items + 1] = {type = 'rect', x = left, y = y, w = 4, h = lh, color = {0.20, 0.47, 0.86}}
    end
    y = y + lh + (style == 'h1' and 10 or 4)
  end
  for _, p in ipairs(doc.paragraphs or {}) do
    local style = p.style or 'normal'
    local text = p.text or ''
    local size = (style == 'h1' and 20) or (style == 'h2' and 15) or (style == 'code' and 9) or 11
    local maxchars = math.floor((PW - left - right - (style == 'quote' and 18 or 0)) / (size * (style == 'code' and 0.6 or 0.5)))
    local sub = {}
    for line in ((text == '' and '\n' or text) .. '\n'):gmatch('([^\n]*)\n') do sub[#sub + 1] = line end
    if #sub == 0 then sub[1] = '' end
    for i, line in ipairs(sub) do
      if line == '' then
        if y + 10 > PH - bottom then newpage() else y = y + 10 end
      else
        for j, w in ipairs(wrap_line(line, maxchars)) do
          local prefix = (style == 'bullet' and j == 1) and '- ' or ''
          place(style, prefix .. w)
        end
      end
    end
  end
  return pages
end

function M.encode(doc, ext)
  ext = (ext or ''):lower()
  if ext == 'md' then return docfmt.encode_md(doc) end
  if ext == 'txt' then return docfmt.encode_txt(doc) end
  if ext == 'docx' then return docx.encode(doc) end
  if ext == 'pdf' then return pdf.encode(M.paginate(doc), {title = doc.title or 'Untitled'}) end
  return nil, 'Nevis cannot write .' .. ext
end

function M.decode(data, ext)
  ext = (ext or ''):lower()
  local d, err
  if ext == 'md' then d = docfmt.decode_md(data)
  elseif ext == 'txt' then d = docfmt.decode_txt(data)
  elseif ext == 'docx' then d, err = docx.decode(data)
  elseif ext == 'pdf' then
    local r
    r, err = pdf.decode(data)
    if not r then return nil, err end
    local paras = {}
    for pi, page in ipairs(r.pages) do
      local lines = {}
      for line in (page.text .. '\n'):gmatch('([^\n]*)\n') do lines[#lines + 1] = line end
      if #lines == 0 then lines[1] = '' end
      for _, line in ipairs(lines) do paras[#paras + 1] = {text = line, style = 'normal'} end
      if pi < #r.pages then paras[#paras + 1] = {text = '', style = 'normal'} end
    end
    if #paras == 0 then paras[1] = {text = '', style = 'normal'} end
    return {title = 'PDF text', paragraphs = paras}
  else
    return nil, 'Nevis cannot open .' .. ext
  end
  if not d then return nil, err end
  if #d.paragraphs == 0 then d.paragraphs = {{text = '', style = 'normal'}} end
  return d
end

function M.word_count(doc)
  local n = 0
  for _, p in ipairs(doc.paragraphs) do
    for _ in (p.text or ''):gmatch('%S+') do n = n + 1 end
  end
  return n
end

-- ---------------------------------------------------------------------------
-- GUI
-- ---------------------------------------------------------------------------
function M.build(host)
  local state = {doc = M.new_doc('Untitled'), path = '/Home/Documents/Untitled.md', name = 'Untitled', start = 1}
  local doc = state.doc
  local ROWS = 4
  local title = ui.label{text = U.title('Nevis', state.name), style = ui.title, grow = 1}
  local dlg = U.dialog()
  local status = ui.label{text = '', style = ui.mono, height = 20}

  local rows = {}
  local refresh
  local filebar, path
  filebar, path = U.filebar(function(p)
    local data, err = fs.read(p)
    if not data then dlg:open('Open failed', err); return end
    local d, derr = M.decode(data, fs.ext(p))
    if not d then dlg:open('Cannot open file', derr); return end
    state.doc = d; doc = d; state.name = fs.strip_ext(p); state.start = 1
    path.text = p; d.title = fs.strip_ext(p)
    refresh()
    dlg:open('Opened', fs.basename(p) .. ': ' .. #doc.paragraphs .. ' paragraphs')
  end, state.path)

  refresh = function()
    title.text = U.title('Nevis', state.name)
    local paras = doc.paragraphs
    local maxstart = math.max(1, #paras - ROWS + 1)
    if state.start > maxstart then state.start = maxstart end
    if state.start < 1 then state.start = 1 end
    for i = 1, ROWS do
      local idx = state.start + i - 1
      local row = rows[i]
      local p = paras[idx]
      if p then
        row:show(true)
        row.idx = idx
        row[1].text = U.cut(p.style or 'normal', 10)
        row[2].text = p.text or ''
      else
        row:show(false)
        row.idx = nil
      end
    end
    status.text = string.format('par %d-%d of %d   %d words', state.start,
      math.min(state.start + ROWS - 1, #paras), #paras, M.word_count(doc))
  end

  local function sync()
    for i = 1, ROWS do
      local row = rows[i]
      if row.idx and doc.paragraphs[row.idx] then
        doc.paragraphs[row.idx].text = row[2].text or ''
      end
    end
  end

  local function save_to(ext)
    sync()
    local p = path.text:gsub('%.[^.]*$', '') .. '.' .. ext
    local ok, notice = format.pre_save(M.caps, ext)
    if not ok then dlg:open('Cannot save .' .. ext, notice); return end
    local data, err = M.encode(doc, ext)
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

  for i = 1, ROWS do
    local sb = ui.button{text = 'normal', width = 68, height = 36, radius = 8}
    local en = ui.entry{grow = 1, height = 36, hint = 'Type text here', style = ui.body}
    local row = ui.row{height = 36, gap = 6, sb, en}
    row[1], row[2] = sb, en
    sb:on('clicked', function()
      local idx = row.idx
      if not idx then return end
      sync()
      local p = doc.paragraphs[idx]
      p.style = NEXT_STYLE[p.style or 'normal'] or 'normal'
      refresh()
    end)
    en:on('changed', function()
      sync()
      refresh()
    end)
    rows[i] = row
  end

  local newb = mk('New', function()
    dlg:open('New document', 'Clear the current text and start a new document?', function()
      state.doc = M.new_doc('Untitled'); doc = state.doc; state.start = 1; state.name = 'Untitled'
      refresh()
      dlg:open('New document', 'Started a new document.')
    end)
  end)
  local addb = mk('+Para', function()
    sync()
    doc.paragraphs[#doc.paragraphs + 1] = {text = '', style = 'normal'}
    state.start = math.max(1, #doc.paragraphs - ROWS + 1)
    refresh()
  end)
  local delb = mk('Del', function()
    sync()
    if #doc.paragraphs > 1 then table.remove(doc.paragraphs) end
    state.start = math.max(1, math.min(state.start, #doc.paragraphs - ROWS + 1))
    refresh()
  end)
  local prevb = mk('<', function() state.start = math.max(1, state.start - ROWS); refresh() end, {width = 34})
  local nextb = mk('>', function() state.start = state.start + ROWS; refresh() end, {width = 34})

  local savedocx = mk('Save .docx', function() save_to('docx') end)
  local savepdf = mk('Save .pdf', function() save_to('pdf') end, {primary = true})
  local savemd = mk('Save .md', function() save_to('md') end)
  local savetxt = mk('Save .txt', function() save_to('txt') end)

  local root = ui.column{gap = 6, grow = 1,
    ui.row{height = 34, title},
    filebar,
    ui.row{height = 34, gap = 6, savedocx, savepdf, savemd, savetxt, newb, addb, delb, prevb, nextb},
    rows[1], rows[2], rows[3], rows[4],
    ui.space{}, status, dlg}
  refresh()
  return root
end

M.run = function() U.run_app(M, 'nevis') end
return M
