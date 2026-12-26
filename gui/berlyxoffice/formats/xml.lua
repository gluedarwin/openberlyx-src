-- xml.lua - small namespace-tolerant XML tokeniser, DOM and writer.
local M = {}

local function unescape(s)
  return (s:gsub('&#x(%x+);', function(h) return string.char(tonumber(h, 16) % 256) end)
    :gsub('&#(%d+);', function(d) return string.char(tonumber(d) % 256) end)
    :gsub('&lt;', '<'):gsub('&gt;', '>'):gsub('&quot;', '"'):gsub('&apos;', "'")
    :gsub('&amp;', '&'))
end

local function parse_attrs(s)
  local attrs, order = {}, {}
  local i, n = 1, #s
  while i <= n do
    local ws = s:match('^[%s/]*', i) or ''
    i = i + #ws
    if i > n then break end
    local name = s:match('^([%w_%-%.:]+)', i)
    if not name then return nil, 'malformed attribute' end
    i = i + #name
    i = i + #(s:match('^%s*', i) or '')
    if s:sub(i, i) ~= '=' then return nil, 'malformed attribute' end
    i = i + 1
    i = i + #(s:match('^%s*', i) or '')
    local q = s:sub(i, i)
    if q ~= '"' and q ~= "'" then return nil, 'unquoted attribute value' end
    local k = s:find(q, i + 1, true)
    if not k then return nil, 'unterminated attribute value' end
    attrs[name] = unescape(s:sub(i + 1, k - 1))
    order[#order + 1] = name
    i = k + 1
  end
  return attrs, order
end

-- Parse into a DOM. Returns root {type='document', children={...}} or nil, err.
function M.parse(src)
  if type(src) ~= 'string' then return nil, 'XML source must be a string' end
  src = src:gsub('^\239\187\191', '')
  local root = {type = 'document', children = {}}
  local stack = {root}
  local i, n = 1, #src
  local depth_max = 200
  while i <= n do
    local lt = src:find('<', i, true)
    if not lt then
      local text = src:sub(i)
      if #text > 0 then
        stack[#stack].children[#stack[#stack].children + 1] = {type = 'text', text = unescape(text)}
      end
      break
    end
    if lt > i then
      stack[#stack].children[#stack[#stack].children + 1] = {type = 'text', text = unescape(src:sub(i, lt - 1))}
    end
    if src:sub(lt, lt + 3) == '<!--' then
      local e = src:find('-->', lt + 4, true)
      if not e then return nil, 'unterminated XML comment' end
      i = e + 3
    elseif src:sub(lt, lt + 8) == '<![CDATA[' then
      local e = src:find(']]>', lt + 9, true)
      if not e then return nil, 'unterminated CDATA section' end
      stack[#stack].children[#stack[#stack].children + 1] = {type = 'text', text = src:sub(lt + 9, e - 1)}
      i = e + 3
    elseif src:sub(lt, lt + 1) == '<?' then
      local e = src:find('?>', lt + 2, true)
      if not e then return nil, 'unterminated processing instruction' end
      i = e + 2
    elseif src:sub(lt, lt + 1) == '<!' then
      local e = src:find('>', lt + 2, true)
      if not e then return nil, 'unterminated declaration' end
      i = e + 1
    elseif src:sub(lt, lt + 1) == '</' then
      local e = src:find('>', lt + 2, true)
      if not e then return nil, 'unterminated closing tag' end
      local name = src:sub(lt + 2, e - 1):match('^%s*([%w_%-%.:]+)')
      if not name then return nil, 'malformed closing tag' end
      local top = stack[#stack]
      if top.type ~= 'element' or top.name ~= name then
        return nil, 'mismatched XML tag: expected </' .. tostring(top.name) .. '> but found </' .. name .. '>'
      end
      stack[#stack] = nil
      i = e + 1
    else
      local e = src:find('>', lt + 1, true)
      if not e then return nil, 'unterminated XML tag' end
      local close = src:sub(e - 1, e - 1) == '/'
      local inner = src:sub(lt + 1, close and e - 2 or e - 1)
      local name, rest = inner:match('^([%w_%-%.:]+)(.*)$')
      if not name then return nil, 'malformed XML tag' end
      local attrs, order = parse_attrs(rest)
      if not attrs then return nil, order end
      local node = {type = 'element', name = name, attrs = attrs, attr_order = order, children = {}}
      local parent = stack[#stack]
      parent.children[#parent.children + 1] = node
      if not close then
        stack[#stack + 1] = node
        if #stack > depth_max then return nil, 'XML nesting too deep' end
      end
      i = e + 1
    end
  end
  if #stack ~= 1 then return nil, 'unclosed XML element: ' .. tostring(stack[#stack].name) end
  return root
end

-- DOM helpers
function M.localname(name)
  if not name then return nil end
  return name:match('^[^:]+:(.+)$') or name
end
function M.children(node, name)
  local out = {}
  if not node then return out end
  for _, c in ipairs(node.children) do
    if c.type == 'element' and (not name or M.localname(c.name) == name or c.name == name) then
      out[#out + 1] = c
    end
  end
  return out
end
function M.child(node, name)
  return M.children(node, name)[1]
end
function M.text(node)
  if not node then return '' end
  local out = {}
  local function walk(n)
    for _, c in ipairs(n.children) do
      if c.type == 'text' then out[#out + 1] = c.text
      elseif c.type == 'element' then walk(c) end
    end
  end
  walk(node)
  return table.concat(out)
end
function M.attr(node, name)
  if not node or not node.attrs then return nil end
  if node.attrs[name] ~= nil then return node.attrs[name] end
  for k, v in pairs(node.attrs) do
    if M.localname(k) == name then return v end
  end
  return nil
end
function M.find(node, name)
  local out = {}
  local function walk(n)
    for _, c in ipairs(n.children) do
      if c.type == 'element' then
        if M.localname(c.name) == name or c.name == name then out[#out + 1] = c end
        walk(c)
      end
    end
  end
  walk(node)
  return out
end
function M.findAll(node, name)
  local out = {}
  local function walk(n)
    for _, c in ipairs(n.children) do
      if c.type == 'element' then
        if M.localname(c.name) == name then out[#out + 1] = c end
        walk(c)
      end
    end
  end
  walk(node)
  return out
end

-- Writer: accepts strings (escaped automatically by builder) or explicit nodes.
local function esc(s) return (tostring(s):gsub('&', '&amp;'):gsub('<', '&lt;'):gsub('>', '&gt;')) end
local function escattr(s) return esc(s):gsub('"', '&quot;') end
local function emit(node, out)
  if type(node) == 'string' then out[#out + 1] = esc(node); return end
  if type(node) == 'number' then out[#out + 1] = tostring(node); return end
  if node.type == 'raw' then out[#out + 1] = node.text; return end
  if node.type == 'text' then out[#out + 1] = esc(node.text); return end
  if node.type == 'document' then
    for _, c in ipairs(node.children) do emit(c, out) end
    return
  end
  out[#out + 1] = '<' .. node.name
  if node.attrs then
    local keys = node.attr_order or {}
    local seen = {}
    for _, k in ipairs(keys) do
      out[#out + 1] = ' ' .. k .. '="' .. escattr(node.attrs[k]) .. '"'
      seen[k] = true
    end
    for k, v in pairs(node.attrs) do
      if not seen[k] then out[#out + 1] = ' ' .. k .. '="' .. escattr(v) .. '"' end
    end
  end
  local kids = node.children or {}
  if #kids == 0 and not node.force_open then
    out[#out + 1] = '/>'
  else
    out[#out + 1] = '>'
    for _, c in ipairs(kids) do emit(c, out) end
    out[#out + 1] = '</' .. node.name .. '>'
  end
end
function M.stringify(node, header)
  local out = {}
  if header ~= false then out[#out + 1] = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n' end
  emit(node, out)
  return table.concat(out)
end
-- Convenience constructors
function M.el(name, attrs, children)
  local node = {type = 'element', name = name, attrs = {}, children = {}, attr_order = {}}
  if attrs then
    for k, v in pairs(attrs) do
      node.attrs[k] = v
      node.attr_order[#node.attr_order + 1] = k
    end
  end
  if children then
    for _, c in ipairs(children) do
      if type(c) == 'string' or type(c) == 'number' then c = {type = 'text', text = tostring(c)} end
      node.children[#node.children + 1] = c
    end
  end
  return node
end
M.escape = esc
M.attr_escape = escattr
return M
