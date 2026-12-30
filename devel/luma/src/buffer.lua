-- Selections use zero-based byte offsets. Only screen columns count codepoints.
local B = {}
B.__index = B
local min, max = math.min, math.max
local function words(s)
  local t = {}
  for k in s:gmatch("%S+") do
    t[k] = true
  end
  return t
end
B.keywords = words(
  "and break do else elseif end false for function goto if in local nil not or repeat return then true until while"
)
local opening = { ["("] = ")", ["{"] = "}", ["["] = "]" }
local function length(s)
  return select(2, s:gsub("[^\128-\191]", ""))
end
local function offset(s, col)
  if col <= 0 then
    return 0
  end
  for i in s:gmatch("()[^\128-\191]") do
    if col == 0 then
      return i - 1
    end
    col = col - 1
  end
  return #s
end
B.length, B.offset = length, offset
function B.new(name, src)
  local self = setmetatable(
    { name = name, text = src, saved = src, cursors = { { 0, 0 } }, top = 1, left = 0, fold = {}, bp = {}, undo = {}, redo = {} },
    B
  )
  self:scan()
  return self
end
function B:point(n)
  local l, h = 1, #self.lines
  while l < h do
    local m = math.ceil((l + h) / 2)
    if self.lines[m].at > n then
      h = m - 1
    else
      l = m
    end
  end
  local row = self.lines[l]
  return l, length(row.s:sub(1, n - row.at))
end
function B:pos(i, x)
  local row = self.lines[max(1, min(i, #self.lines))]
  return row.at + offset(row.s, x)
end
function B:seek(n, extend)
  local c = self.cursors[#self.cursors]
  n = max(0, min(#self.text, n))
  self.cursors = { { n, extend and c[2] or n } }
end
function B:primary()
  return self.cursors[#self.cursors][1]
end
function B:range()
  local c = self.cursors[#self.cursors]
  return min(c[1], c[2]), max(c[1], c[2])
end
function B:selected()
  local a, b = self:range()
  return self.text:sub(a + 1, b), a, b
end
function B:word()
  local p = self:primary()
  local l = self.text:sub(1, p):match("[%w_]*$")
  local r = self.text:sub(p + 1):match("^[%w_]*")
  return l .. r, p - #l, p + #r
end
-- Resolve simple lexical locals, function parameters and dotted method names.
-- Keep dynamic table lookups unresolved so they can be reviewed across files.
local function bind(tokens)
  local scopes = { {} }
  local pending, params
  local function push()
    scopes[#scopes + 1] = {}
  end
  local function declare(t)
    scopes[#scopes][t.w] = t
    t.binding, t.def = t, true
  end
  for i, t in ipairs(tokens) do
    local w = t.w
    local prev = tokens[i - 1] and tokens[i - 1].w
    local before = tokens[i - 2] and tokens[i - 2].w
    if w == "function" then
      pending = true
    elseif w == "(" and pending then
      push()
      pending, params = false, true
    elseif w == ")" then
      params = false
    elseif w == "then" or w == "do" or w == "repeat" then
      push()
    elseif w == "else" then
      scopes[#scopes] = {}
    elseif w == "end" or w == "until" or w == "elseif" then
      if #scopes > 1 then
        table.remove(scopes)
      end
    elseif t.kind == "name" then
      if t.member then
        t.owner = before
      elseif prev == "local" or (prev == "function" and before == "local") or params then
        declare(t)
      elseif not ((prev == "{" or prev == ",") and tokens[i + 1] and tokens[i + 1].w == "=") then
        for j = #scopes, 1, -1 do
          if scopes[j][w] then
            t.binding = scopes[j][w]
            break
          end
        end
      end
    end
  end
end
-- Parse the parts needed by the editor and let LuaJIT do syntax diagnostics.
function B:scan()
  local lines, tokens, outline, brackets, pairs, blocks = {}, {}, {}, {}, {}, {}
  local lang, long, levels = B.keywords, nil, 0
  local previous
  for s in (self.text .. "\n"):gmatch("(.-)\n") do
    local line = #lines + 1
    local row = {
      s = s,
      at = lines[line - 1] and (lines[line - 1].at + #lines[line - 1].s + 1) or 0,
      indent = levels,
      literal = long ~= nil,
    }
    lines[line] = row
    local i = 1
    while i <= #s do
      local start = i
      local k, sub = s:sub(i, i), s:sub(i)
      local kind = "ink"
      if long or sub:match("^%[=*%[") or sub:match("^%-%-%[=*%[") then
        if not long then
          local lead, eq = sub:match("^(%-*%[(=*)%[)")
          long = { "]" .. eq .. "]", k == "-" and "comment" or "string" }
          i = i + #lead
        end
        kind = long[2]
        local _, last = s:find(long[1], i, true)
        i = (last or #s) + 1
        if last then
          long = nil
        end
      elseif sub:sub(1, 2) == "--" then
        i, kind = #s + 1, "comment"
      elseif k == "'" or k == '"' then
        kind = "string"
        i = i + 1
        while i <= #s do
          local ch = s:sub(i, i)
          i = i + 1
          if ch == k then
            break
          end
          if ch == "\\" then
            i = i + 1
          end
        end
      elseif k:match("[%a_]") then
        local w = sub:match("^[%a_][%w_]*")
        kind = lang[w] and "keyword" or "name"
        i = i + #w
      elseif k:match("%d") then
        kind = "number"
        i = i + #sub:match("^[%w%.]+")
      elseif k:match("%s") then
        i = i + #sub:match("^%s+")
        kind = "space"
      else
        i = i + 1
      end
      local w = s:sub(start, i - 1)
      local t = { w = w, at = row.at + start - 1, line = line, kind = kind }
      row[#row + 1] = t
      if kind ~= "space" and kind ~= "comment" then
        if not row.first then
          row.first = w
          if
            w == "end"
            or w == "until"
            or w == "else"
            or w == "elseif"
            or w == "}"
            or w == ")"
            or w == "]"
          then
            row.indent = max(0, levels - 1)
          end
        end
        local last = blocks[#blocks]
        if opening[w] or w == "function" or w == "if" or w == "do" or w == "repeat" then
          blocks[#blocks + 1] =
            { line = line, at = t.at, close = opening[w] or (w == "repeat" and "until" or "end") }
          levels = levels + 1
        elseif last and last.close == w then
          if line > last.line then
            lines[last.line].finish = line
          end
          if #w == 1 then
            pairs[last.at], pairs[t.at] = t.at, last.at
          end
          levels = levels - 1
          blocks[#blocks] = nil
        end
        if kind == "name" then
          t.member = previous and (previous.w == "." or previous.w == ":")
          local fn = previous and previous.w == "function"
          if t.member and row.s:sub(1, start - 1):match("function%s+[%w_]+[%.:]$") then
            fn = true
            if outline[#outline] and outline[#outline].line == line then
              outline[#outline].def = nil
              outline[#outline] = nil
            end
          end
          if
            fn
            or (previous and previous.w == "local")
            or (not t.member and levels == 0 and row.first == w and sub:match("^[%w_]+%s*=[^=]"))
          then
            t.def = true
            t.fn = fn or sub:match("^[%w_]+%s*=%s*function")
            outline[#outline + 1] = t
          end
          if sub:match("^[%w_]+%s*%(") or fn then
            t.color = "call"
          end
          if w == "ui" or w == "require" or w == "test" then
            t.color = "api"
          end
        end
        tokens[#tokens + 1] = t
        previous = t
      end
    end
  end
  bind(tokens)
  self.lines, self.tokens, self.outline, self.pairs = lines, tokens, outline, pairs
  self.error, self.issue = nil, nil
  local _, err = loadstring(self.text, "@" .. self.name)
  if err then
    local n, msg = err:match(":(%d+): (.+)")
    self.issue, self.error = min(#lines, tonumber(n) or 1), msg or err
  end
end
local function push(stack, out)
  stack[#stack + 1] = { out.text, out.cursors }
  if #stack > 60 then
    table.remove(stack, 1)
  end
end
function B:history(reverse)
  local from, to = self.undo, self.redo
  if reverse then
    from, to = to, from
  end
  if #from == 0 then
    return
  end
  push(to, self)
  self.text, self.cursors = unpack(table.remove(from))
  self.fold = {}
  self:scan()
end
-- Apply changes simultaneously in old document order, coalescing duplicates.
function B:change(edits)
  if #edits == 0 then
    return
  end
  table.sort(edits, function(a, b)
    return a[1] < b[1] or (a[1] == b[1] and a[2] > b[2])
  end)
  push(self.undo, self)
  self.redo, self.fold = {}, {}
  local result, nextC, last, p = {}, {}, 0, 0
  local prev
  for _, e in ipairs(edits) do
    local a, b, text = e[1], e[2], e[3]
    if a >= last and a ~= prev then
      result[#result + 1] = self.text:sub(last + 1, a)
      result[#result + 1] = text
      p = p + a - last + #text
      local n = p - (e[4] or 0)
      nextC[#nextC + 1] = { n, n }
      last, prev = b, a
    end
  end
  result[#result + 1] = self.text:sub(last + 1)
  self.text, self.cursors = table.concat(result), nextC
  self:scan()
end
function B:set(src, where)
  self:change({ { 0, #self.text, src } })
  self:seek(where or 0)
end
function B:move(key, shift)
  local cs = {}
  for _, c in ipairs(self.cursors) do
    local n = c[1]
    local i, x = self:point(n)
    if key == 256 then
      n = self:pos(i, x - 1)
      if x == 0 then
        n = max(0, n - 1)
      end
    elseif key == 257 then
      n = x == length(self.lines[i].s) and min(#self.text, n + 1) or self:pos(i, x + 1)
    elseif key == 264 then
      n = self:pos(i, 0)
    elseif key == 265 then
      n = self:pos(i, math.huge)
    else
      local step = ({ [258] = -1, [259] = 1, [262] = -15, [263] = 15 })[key]
      n = self:pos(i + step, x)
    end
    cs[#cs + 1] = { n, shift and c[2] or n }
  end
  self.cursors = cs
end
function B:input(input, key, pair)
  local edits = {}
  for _, c in ipairs(self.cursors) do
    local a, b = min(c[1], c[2]), max(c[1], c[2])
    local s, back = input or "", 0
    local i, x = self:point(a)
    local before = self.lines[i].s:sub(1, a - self.lines[i].at)
    local next = self.text:sub(b + 1, b + 1)
    if key == 8 or key == 260 then
      s = ""
      if a == b then
        if key == 8 then
          if opening[before:sub(-1)] == next then
            b = b + 1
          end
          a = x == 0 and max(0, a - 1) or self:pos(i, x - 1)
        else
          b = min(#self.text, b + 1)
          while self.text:sub(b + 1, b + 1):match("[\128-\191]") do
            b = b + 1
          end
        end
      end
    elseif key == 13 then
      local pad = before:match("^%s*")
      s = "\n" .. pad
      if
        before:match("[{%[(]%s*$")
        or before:match("then%s*$")
        or before:match("do%s*$")
        or before:match("function%s*[%w_%.:]*%b()%s*$")
      then
        s = s .. "  "
        if opening[before:sub(-1)] == next then
          s = s .. "\n" .. pad
          back = 1 + #pad
        end
      end
    elseif key == 9 then
      s = "  "
    elseif pair and s == next and s:match("[%)%]%}\"']") and a == b then
      b = b + 1
    elseif pair and (opening[s] or s == '"' or s == "'") then
      s = s .. self.text:sub(a + 1, b) .. (opening[s] or s)
      back = 1
    end
    edits[#edits + 1] = { a, b, s, back }
  end
  self:change(edits)
end
function B:format()
  local out = {}
  for i, row in ipairs(self.lines) do
    local s = row.s:match("^%s*(.-)%s*$")
    out[i] = row.literal and row.s or (s == "" and "" or string.rep("  ", row.indent) .. s)
  end
  local i = self:point(self:primary())
  self:set(table.concat(out, "\n"))
  self:seek(self:pos(i, 0))
end
function B:visible()
  local rows, i = {}, 1
  while self.lines[i] do
    rows[#rows + 1] = i
    i = (self.fold[i] and self.lines[i].finish or i) + 1
  end
  return rows
end
function B:rectangle(i, x, j, y)
  self.cursors = {}
  for n = min(i, j), max(i, j) do
    self.cursors[#self.cursors + 1] = { self:pos(n, y), self:pos(n, x) }
  end
end
return B
