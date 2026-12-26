-- doc.lua - plain text (.txt) and Markdown (.md) import/export for Nevis.
-- Markdown is intentionally a small subset: headings (#, ##), '>' quotes,
-- '- ' bullets and ``` fenced code. Inline emphasis is left as literal text.
local M = {}

local function strip_md(line)
  local st = 'normal'
  local text = line
  if text:match('^#%s+') then st = 'h1'; text = text:gsub('^#%s+', '')
  elseif text:match('^##%s+') then st = 'h2'; text = text:gsub('^##%s+', '')
  elseif text:match('^>%s?') then st = 'quote'; text = text:gsub('^>%s?', '')
  elseif text:match('^%-%s+') then st = 'bullet'; text = text:gsub('^%-%s+', '')
  elseif text:match('^%*%s+') then st = 'bullet'; text = text:gsub('^%*%s+', '') end
  return text, st
end

-- doc = {paragraphs = {{text=, style=...}}}
function M.encode_md(doc)
  local out = {}
  for i, p in ipairs(doc.paragraphs or {}) do
    local t, st = p.text or '', p.style or 'normal'
    if st == 'h1' then out[#out + 1] = '# ' .. t
    elseif st == 'h2' then out[#out + 1] = '## ' .. t
    elseif st == 'quote' then out[#out + 1] = '> ' .. t
    elseif st == 'bullet' then out[#out + 1] = '- ' .. t
    elseif st == 'code' then out[#out + 1] = '    ' .. t
    else out[#out + 1] = t end
    if i < #doc.paragraphs then out[#out + 1] = '' end
  end
  return table.concat(out, '\n') .. '\n'
end

function M.decode_md(text)
  local paras = {}
  local infence = false
  local buf = {}
  local function flush()
    if #buf > 0 then paras[#paras + 1] = {text = table.concat(buf, '\n'), style = 'normal'}; buf = {} end
  end
  text = text:gsub('\r\n', '\n'):gsub('\r', '\n')
  for line in (text .. '\n'):gmatch('([^\n]*)\n') do
    if line:match('^%s*```') then
      if infence then
        paras[#paras + 1] = {text = table.concat(buf, '\n'), style = 'code'}
        buf = {}
        infence = false
      else
        flush()
        infence = true
      end
    elseif infence then
      buf[#buf + 1] = line
    elseif line == '' then
      flush()
    elseif line:match('^    ') then
      local c = line:gsub('^    ', '')
      buf[#buf + 1] = c
    else
      flush()
      local t, st = strip_md(line)
      paras[#paras + 1] = {text = t, style = st}
    end
  end
  if #buf > 0 then paras[#paras + 1] = {text = table.concat(buf, '\n'), style = infence and 'code' or 'normal'} end
  return {paragraphs = paras}
end

function M.encode_txt(doc)
  local out = {}
  for _, p in ipairs(doc.paragraphs or {}) do out[#out + 1] = p.text or '' end
  return table.concat(out, '\n') .. '\n'
end

function M.decode_txt(text)
  local paras = {}
  text = text:gsub('\r\n', '\n'):gsub('\r', '\n')
  for line in (text .. '\n'):gmatch('([^\n]*)\n') do
    paras[#paras + 1] = {text = line, style = 'normal'}
  end
  if #paras > 1 and paras[#paras].text == '' then paras[#paras] = nil end
  return {paragraphs = paras}
end

return M
