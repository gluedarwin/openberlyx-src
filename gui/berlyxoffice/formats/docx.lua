-- docx.lua - WordprocessingML (.docx) reader/writer built on our ZIP+XML.
-- Styles: normal, h1, h2, quote, bullet, code. Direct character formatting,
-- tables, images and page layout settings are not written (see FORMAT GAPS).
local zip = require('zip')
local xml = require('xml')
local M = {}

local CT = [[<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/></Types>]]
local RELS = [[<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/></Relationships>]]

local function esc(s)
  return (tostring(s):gsub('&', '&amp;'):gsub('<', '&lt;'):gsub('>', '&gt;'))
end

-- doc = {paragraphs = {{text=, style='normal'|'h1'|'h2'|'quote'|'bullet'|'code'}}}
function M.encode(doc)
  local parts = {[[<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body>]]}
  for _, p in ipairs(doc.paragraphs or {}) do
    local style = p.style or 'normal'
    local text = p.text or ''
    local ppr = ''
    local rpr = ''
    if style == 'h1' then ppr = '<w:pPr><w:pStyle w:val="Heading1"/></w:pPr>'
    elseif style == 'h2' then ppr = '<w:pPr><w:pStyle w:val="Heading2"/></w:pPr>'
    elseif style == 'quote' then ppr = '<w:pPr><w:pStyle w:val="Quote"/></w:pPr>'
    elseif style == 'bullet' then text = '\226\128\162 ' .. text
    elseif style == 'code' then rpr = '<w:rPr><w:rFonts w:ascii="Courier New" w:hAnsi="Courier New"/></w:rPr>' end
    local runs = {}
    local pos = 1
    while pos <= #text or #text == 0 do
      local chunk = text:sub(pos, pos + 15)
      runs[#runs + 1] = '<w:r>' .. rpr .. '<w:t xml:space="preserve">' .. esc(chunk) .. '</w:t></w:r>'
      pos = pos + 16
      if #text == 0 or pos > #text then break end
    end
    parts[#parts + 1] = '<w:p>' .. ppr .. table.concat(runs) .. '</w:p>'
  end
  parts[#parts + 1] = [[<w:sectPr><w:pgSz w:w="11906" w:h="16838"/><w:pgMar w:top="1440" w:right="1440" w:bottom="1440" w:left="1440"/></w:sectPr></w:body></w:document>]]
  local document = table.concat(parts)
  return zip.build({
    {name = '[Content_Types].xml', data = CT, store = true},
    {name = '_rels/.rels', data = RELS, store = true},
    {name = 'word/document.xml', data = document},
  })
end

function M.decode(data)
  local z, err = zip.parse(data)
  if not z then return nil, 'Not a Word document: ' .. tostring(err) end
  local docxml = z.files['word/document.xml']
  if not docxml then return nil, 'Word document has no main document part' end
  local dom, xerr = xml.parse(docxml.data)
  if not dom then return nil, 'Word document XML is damaged: ' .. tostring(xerr) end
  local root = xml.children(dom)[1] or dom
  local body = xml.child(root, 'body') or root
  local paras = {}
  for _, p in ipairs(xml.children(body, 'p')) do
    local ppr = xml.child(p, 'pPr')
    local pstyle = ppr and xml.child(ppr, 'pStyle')
    local val = pstyle and (xml.attr(pstyle, 'val') or '') or ''
    local style = 'normal'
    local lv = val:lower()
    if lv:find('heading1') or lv == 'title' then style = 'h1'
    elseif lv:find('heading2') then style = 'h2'
    elseif lv:find('quote') then style = 'quote'
    elseif lv:find('list') then style = 'bullet' end
    local out = {}
    for _, r in ipairs(xml.children(p, 'r')) do
      for _, c in ipairs(r.children) do
        if c.type == 'element' then
          local ln = xml.localname(c.name)
          if ln == 't' then out[#out + 1] = xml.text(c)
          elseif ln == 'tab' then out[#out + 1] = '    '
          elseif ln == 'br' then out[#out + 1] = '\n' end
        end
      end
    end
    paras[#paras + 1] = {text = table.concat(out), style = style}
  end
  return {paragraphs = paras}
end

return M
