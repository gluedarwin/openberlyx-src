-- serialize.lua - small JSON-like and INI-like serialisers for native formats.
local M = {}

local function esc(s)
  return '"' .. s:gsub('[%c"\\]', function(c)
    if c == '"' then return '\\"'
    elseif c == '\\' then return '\\\\'
    elseif c == '\n' then return '\\n'
    elseif c == '\r' then return '\\r'
    elseif c == '\t' then return '\\t' end
    return string.format('\\u%04x', c:byte())
  end) .. '"'
end

function M.json_encode(v, indent, seen)
  local t = type(v)
  if t == 'nil' then return 'null'
  elseif t == 'boolean' then return v and 'true' or 'false'
  elseif t == 'number' then
    if v ~= v or v == math.huge or v == -math.huge then return 'null' end
    if v == math.floor(v) and math.abs(v) < 1e15 then return string.format('%d', v) end
    return string.format('%.14g', v)
  elseif t == 'string' then return esc(v)
  end
  seen = seen or {}
  if seen[v] then return 'null' end
  seen[v] = true
  local parts = {}
  if #v > 0 or next(v) == nil then
    for i = 1, #v do parts[i] = M.json_encode(v[i], indent, seen) end
    seen[v] = nil
    return '[' .. table.concat(parts, ',') .. ']'
  end
  local keys = {}
  for k in pairs(v) do keys[#keys + 1] = tostring(k) end
  table.sort(keys)
  for _, k in ipairs(keys) do
    parts[#parts + 1] = esc(k) .. ':' .. M.json_encode(v[k], indent, seen)
  end
  seen[v] = nil
  return '{' .. table.concat(parts, ',') .. '}'
end

function M.json_decode(s)
  if type(s) ~= 'string' then return nil, 'JSON value must be text' end
  local pos, n = 1, #s
  local function ws() pos = s:match('^%s*()', pos) end
  local parse
  local function str()
    pos = pos + 1
    local out = {}
    while true do
      local c = s:sub(pos, pos)
      if c == '' then error('unterminated string', 0) end
      if c == '"' then pos = pos + 1; break end
      if c == '\\' then
        local e = s:sub(pos + 1, pos + 1)
        if e == 'n' then out[#out + 1] = '\n'; pos = pos + 2
        elseif e == 't' then out[#out + 1] = '\t'; pos = pos + 2
        elseif e == 'r' then out[#out + 1] = '\r'; pos = pos + 2
        elseif e == 'b' then out[#out + 1] = '\b'; pos = pos + 2
        elseif e == 'f' then out[#out + 1] = '\f'; pos = pos + 2
        elseif e == 'u' then
          local h = s:sub(pos + 2, pos + 5)
          local cp = tonumber(h, 16)
          if not cp then error('bad unicode escape', 0) end
          out[#out + 1] = cp < 128 and string.char(cp) or '?'
          pos = pos + 6
        else out[#out + 1] = e; pos = pos + 2 end
      else
        out[#out + 1] = c
        pos = pos + 1
      end
    end
    return table.concat(out)
  end
  parse = function()
    ws()
    local c = s:sub(pos, pos)
    if c == '{' then
      pos = pos + 1
      local obj = {}
      ws()
      if s:sub(pos, pos) == '}' then pos = pos + 1; return obj end
      while true do
        ws()
        if s:sub(pos, pos) ~= '"' then error('expected key', 0) end
        local k = str()
        ws()
        if s:sub(pos, pos) ~= ':' then error('expected colon', 0) end
        pos = pos + 1
        obj[k] = parse()
        ws()
        local d = s:sub(pos, pos)
        if d == ',' then pos = pos + 1
        elseif d == '}' then pos = pos + 1; break
        else error('expected , or }', 0) end
      end
      return obj
    elseif c == '[' then
      pos = pos + 1
      local arr = {}
      ws()
      if s:sub(pos, pos) == ']' then pos = pos + 1; return arr end
      while true do
        arr[#arr + 1] = parse()
        ws()
        local d = s:sub(pos, pos)
        if d == ',' then pos = pos + 1
        elseif d == ']' then pos = pos + 1; break
        else error('expected , or ]', 0) end
      end
      return arr
    elseif c == '"' then return str()
    elseif s:sub(pos, pos + 3) == 'true' then pos = pos + 4; return true
    elseif s:sub(pos, pos + 4) == 'false' then pos = pos + 5; return false
    elseif s:sub(pos, pos + 3) == 'null' then pos = pos + 4; return nil
    else
      local num = s:match('^%-?%d+%.?%d*[eE]?[+-]?%d*', pos)
      if not num or num == '' then error('unexpected character in JSON', 0) end
      pos = pos + #num
      return tonumber(num)
    end
  end
  local ok, res = pcall(parse)
  if not ok then return nil, tostring(res) end
  return res
end

-- INI-like sections: [[section]] ... key=value
function M.ini_encode(t)
  local out = {}
  local keys = {}
  for k in pairs(t) do keys[#keys + 1] = k end
  table.sort(keys)
  for _, k in ipairs(keys) do
    out[#out + 1] = '[' .. k .. ']'
    local sub = t[k]
    local sk = {}
    for kk in pairs(sub) do sk[#sk + 1] = kk end
    table.sort(sk)
    for _, kk in ipairs(sk) do
      local v = sub[kk]
      out[#out + 1] = kk .. '=' .. (type(v) == 'table' and M.json_encode(v) or tostring(v))
    end
  end
  return table.concat(out, '\n') .. '\n'
end
function M.ini_decode(s)
  local t, cur = {}, nil
  for line in s:gmatch('[^\r\n]+') do
    local sec = line:match('^%[([^%]]+)%]%s*$')
    if sec then
      cur = {}
      t[sec] = cur
    elseif cur then
      local k, v = line:match('^([^=]+)=(.*)$')
      if k then
        if v == 'true' then v = true elseif v == 'false' then v = false
        elseif tonumber(v) then v = tonumber(v) end
        cur[k] = v
      end
    end
  end
  return t
end
return M
