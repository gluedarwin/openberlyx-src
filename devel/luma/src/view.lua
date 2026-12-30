local B = require("luma.buffer")
local R = require("luma.runtime")
local min, max, floor = math.min, math.max, math.floor
local V = {}
local c = {
  ink = 0x172442,
  paper = 0xfffcf2,
  panel = 0xeee8d8,
  rule = 0xd7d1be,
  blue = 0x2441bc,
  deep = 0x142c91,
  ice = 0xe5ebff,
  selection = 0xb5cdfd,
  sun = 0xffd344,
  pale = 0xfff0bc,
  dim = 0x626775,
  alert = 0xb8313c,
  comment = 0x66716b,
  string = 0x007660,
  api = 0x145ab8,
  keyword = 0x8839a5,
  number = 0xbd490f,
  call = 0x2044cb,
  white = 0xffffff,
  green = 0x169378,
}
local box, text, hit, button, rule
local count, hits
function V.start()
  hits, count = {}, 0
end
function V.click(x, y)
  for i = #hits, 1, -1 do
    local r = hits[i]
    if x >= r[1] and y >= r[2] and x < r[1] + r[3] and y < r[2] + r[4] then
      r[5](x, y)
      return true
    end
  end
end
function hit(x, y, w, h, fn)
  hits[#hits + 1] = { x, y, w, h, fn }
end
function box(x, y, w, h, color, r)
  if w <= 0 or h <= 0 or count >= 998 then
    return
  end
  count = count + 1
  ui.box(floor(x), floor(y), floor(w), floor(h), color, r)
end
function text(x, y, w, h, s, color, font, align)
  if w < 5 or not s or s == "" or count >= 998 then
    return
  end
  count = count + 1
  if align == "right" then
    local measured = ui.measure(s, font or 0)
    x = x + max(0, w - measured)
    w = max(12, min(measured + 4, w))
    align = nil
  end
  ui.text(floor(x), floor(y), floor(w), floor(h), color or c.ink, font or 0, s, align)
end
function button(x, y, w, h, s, fn, bg, fg, font)
  if bg then
    box(x, y, w, h, bg, 4)
  end
  text(x, y, w, h, s, fg, font or 1, "center")
  hit(x, y, w, h, fn)
end
function rule(x, y, w)
  box(x, y, w, 1, c.rule)
end
-- An eye made of offset scan lines. The pupil follows the active column.
local function eye(x, y, shift)
  box(x + 10, y, 19, 4, c.sun)
  box(x + 5, y + 4, 29, 4, c.sun)
  box(x, y + 8, 39, 10, c.sun)
  box(x + 5, y + 18, 29, 4, c.sun)
  box(x + 10, y + 22, 19, 4, c.sun)
  local p = x + 10 + min(10, shift)
  box(p, y + 4, 10, 18, c.ink)
  box(p + 2, y + 6, 4, 5, c.white)
end
local function toolbar(a)
  local w = a.w
  local _, col = a.b:point(a.b:primary())
  box(0, 0, w, 52, c.blue)
  eye(17, 13, col / 3)
  text(67, 0, 91, 52, "Luma", c.white, 3)
  local x = 154
  for i, t in ipairs(a.menus) do
    local width = ui.measure(t[1], 1) + 22
    button(x, 8, width, 36, t[1], function()
      a:menu(i)
    end, a.menuIndex == i and c.deep or nil, c.white)
    t.x = x
    x = x + width
  end
  local right = w - 12
  for _, item in ipairs({
    { "Run", 89, "run" },
    { "Debug", 78, "debug" },
    { "Test", 65, "test" },
    { "Build", 68, "build" },
    { "Save", 62, "save" },
  }) do
    local name, span, cmd = unpack(item)
    right = right - span
    if right >= x then
      if cmd == "run" then
        box(right, 11, span, 34, c.deep, 4)
        box(right, 8, span, 34, c.sun, 4)
        for i = 0, 4 do
          box(right + 17 + 2 * i, 18 + i, 2, 15 - 2 * i, c.ink)
        end
        button(right + 12, 8, span - 12, 34, name, function()
          a:command(cmd)
        end, nil, c.ink)
        hit(right, 8, span, 34, function()
          a:command(cmd)
        end)
      else
        button(right, 8, span, 34, name, function()
          a:command(cmd)
        end, cmd == "save" and nil or c.deep, c.white)
      end
    end
    right = right - 5
  end
end
local function sidebar(a)
  local p, b, w, h = a.p, a.b, a.side, a.h
  if w == 0 then
    return
  end
  box(0, 52, w, h - 52, c.panel)
  box(w - 1, 52, 1, h - 52, c.rule)
  text(18, 56, w - 56, 40, "PROJECT", c.dim, 1)
  button(w - 44, 59, 32, 32, "+", function()
    a:command("newfile")
  end, nil, c.blue, 3)
  text(18, 94, w - 32, 32, p.name, c.ink, 2)
  hit(0, 95, w, 31, function()
    a:command("open")
  end)
  local y = 135
  local room = max(2, min(7, floor((h - 325) / 31)))
  local start = min(max(1, #p.names - room + 1), a.fileTop or 1)
  for i = start, min(#p.names, start + room - 1) do
    local name = p.names[i]
    local file = p.files[name]
    local active = file == b
    if active then
      box(9, y, w - 18, 31, c.blue, 3)
    end
    local color = active and c.white or c.ink
    text(21, y, 24, 31, name:match("_test%.lua$") and "T" or "#", active and c.sun or c.blue, 4)
    text(45, y, w - 58, 31, name .. (file.saved ~= file.text and " *" or ""), color, active and 1 or 0)
    hit(9, y, w - 18, 31, function()
      a:focus(file)
    end)
    y = y + 32
  end
  a.fileBottom = y
  y = y + 18
  rule(18, y, w - 36)
  text(18, y + 6, w - 60, 36, "OUTLINE", c.dim, 1)
  button(w - 48, y + 6, 32, 32, "...", function()
    a:command("outline")
  end, nil, c.blue, 2)
  y = y + 44
  for _, t in ipairs(b.outline) do
    if y > h - 134 then
      break
    end
    text(21, y, 30, 26, t.fn and "fn" or "=", t.fn and c.keyword or c.dim, 1)
    text(50, y, w - 80, 26, t.w, c.ink)
    text(w - 51, y, 32, 26, tostring(t.line), c.dim, 0, "right")
    local at = t.at
    hit(9, y, w - 18, 26, function()
      a:focus(b, at)
    end)
    y = y + 27
  end
  -- Tear-off command strip
  for i = 11, w - 10, 13 do
    box(i, h - 94, 7, 7, c.paper, 4)
  end
  button(13, h - 74, w - 26, 34, ">_   Terminal", function()
    a:command("terminal")
  end, c.ink, c.white, 4)
end
local function tabs(a)
  local p, b, x, w = a.p, a.b, a.side, a.w
  box(x, 52, w - x, 39, c.panel)
  rule(x, 90, w - x)
  local i = 1
  for j, name in ipairs(p.names) do
    if name == b.name then
      i = j
    end
  end
  local first = max(1, i - floor((w - x) / 154) + 1)
  for j = first, #p.names do
    local file = p.files[p.names[j]]
    local span = min(154, max(116, ui.measure(file.name, 1) + 51))
    if x + span > w then
      break
    end
    local active = b == file
    if active then
      box(x, 52, span, 40, c.paper)
      box(x, 52, span, 4, c.sun)
    end
    box(x + span - 1, 58, 1, 28, c.rule)
    text(x + 17, 54, span - 26, 36, file.name, active and c.blue or c.dim, active and 1 or 0)
    if file.saved ~= file.text then
      box(x + span - 17, 69, 7, 7, c.alert, 4)
    end
    hit(x, 52, span, 40, function()
      a:focus(file)
    end)
    x = x + span
  end
  local line = b:point(b:primary())
  local path = p.name .. "   /   " .. b.name
  for _, t in ipairs(b.outline) do
    if t.fn and line >= t.line and line <= (b.lines[t.line].finish or t.line) then
      path = path .. "   /   " .. t.w
    end
  end
  text(a.side + 20, 92, w - a.side - 182, 32, path, c.dim, 0)
  hit(a.side, 92, w - a.side - 182, 32, function()
    a:command("outline")
  end)
  local label = a.column and "Column  ON" or "Column"
  button(w - 119, 94, 102, 26, label, function()
    a:command("column")
  end, a.column and c.sun or nil, c.blue)
  rule(a.side, 124, w - a.side)
end
local function minimap(a, visible)
  local b, w, h = a.b, a.w, a.h
  local x = w - 75
  box(x, 125, 75, h - 154, 0xf6f3e8)
  box(x, 125, 1, h - 154, c.rule)
  local n = #visible
  local gap = min(5, (h - 166) / max(n, 1))
  box(x + 1, 132 + (b.top - 1) * gap, 74, max(4, min(n, a.rows) * gap), 0xdfe4f8)
  local step = max(1, math.ceil(n / 130))
  for j = 1, n, step do
    local i = visible[j]
    local row = b.lines[i]
    local pad = min(40, #row.s:match("^%s*"))
    local color = i == b.issue and c.alert or (row.first == "local" and 0x7989cf or 0xa9afbc)
    box(x + 7 + pad, 132 + (j - 1) * gap, min(60, #row.s) - pad, 2, color)
  end
  hit(x, 125, 75, h - 154, function(_, y)
    b.top = max(1, min(n, floor((y - 132) / gap) - floor(a.rows / 2) + 1))
  end)
end
local function editor(a)
  local b, h, w = a.b, a.h, a.w
  local x = a.x
  local current, col = b:point(b:primary())
  local at = b:primary()
  local pair = b.pairs[at] and at or (b.pairs[at - 1] and at - 1)
  local visible = b:visible()
  a.visible = visible
  b.top = max(1, min(b.top, #visible))
  if a.follow then
    for j, n in ipairs(visible) do
      if n == current then
        b.top = max(1, min(j, max(b.top, j - a.rows + 1)))
      end
    end
    b.left = max(0, min(col, max(b.left, col - a.cols + 1)))
    a.follow = false
  end
  box(a.side, 125, 65, h - 154, 0xf8f4e9)
  for j = b.top, min(#visible, b.top + a.rows - 1) do
    local i = visible[j]
    local row = b.lines[i]
    local y = 130 + (j - b.top) * a.lh
    if i == current then
      box(a.side, y, w - a.side - 75, a.lh, c.ice)
      a.cx, a.cy = x + (col - b.left) * 11, y
    end
    if b.bp[i] then
      box(a.side + 4, y + 6, 11, 11, c.alert, 6)
    end
    if a.p.coverage and a.p.coverage[b.name] and a.p.coverage[b.name][i] then
      box(a.side, y, 3, a.lh, c.green)
    end
    if row.finish then
      box(x - 25, y + 5, 13, 13, 0xdbe1fd, 2)
      box(x - 22, y + 11, 7, 1, c.blue)
      if b.fold[i] then
        box(x - 19, y + 8, 1, 7, c.blue)
      end
    end
    text(
      a.side + 13,
      y,
      33,
      a.lh,
      tostring(i),
      i == b.issue and c.alert or i == current and c.blue or c.dim,
      0,
      "right"
    )
    local function px(n)
      return x + (B.length(row.s:sub(1, n - row.at)) - b.left) * 11
    end
    local limit = row.at + #row.s
    for _, cursor in ipairs(b.cursors) do
      local from, to = min(unpack(cursor)), max(unpack(cursor))
      if to > row.at and from <= limit and to ~= from then
        local start = max(x, px(max(row.at, from)))
        box(
          start,
          y,
          min(x + a.cols * 11, px(min(to, limit)) + (to > limit and 8 or 0)) - start,
          a.lh,
          c.selection
        )
      end
      if cursor[1] >= row.at and cursor[1] <= limit then
        local pos = px(cursor[1])
        if pos >= x and pos < x + a.cols * 11 then
          box(pos - 1, y + 2, 2, a.lh - 4, c.blue)
        end
      end
    end
    if pair then
      for _, n in ipairs({ pair, b.pairs[pair] }) do
        if n >= row.at and n < limit and px(n) >= x and px(n) < x + a.cols * 11 then
          box(px(n), y + 1, 11, a.lh - 2, c.sun)
        end
      end
    end
    local start = B.offset(row.s, b.left)
    local finish = B.offset(row.s, b.left + a.cols)
    if count + #row > 615 then
      text(x, y, a.cols * 11, a.lh, row.s:sub(start + 1, finish), c.ink, 4)
    else
      for _, t in ipairs(row) do
        local n = t.at - row.at
        local colr = c[t.color or t.kind] or c.ink
        if t.kind ~= "space" and n < finish and n + #t.w > start then
          local p = px(row.at + max(n, start))
          text(p, y, w - p - 75, a.lh, t.w:sub(max(1, start - n + 1), finish - n), colr, 4)
        end
      end
    end
    if b.fold[i] then
      text(px(limit) + 10, y, 62, a.lh, " ...", c.blue, 4)
    end
    if i == b.issue then
      box(x, y + a.lh - 2, min(a.cols * 11, max(11, px(limit) - x)), 2, c.alert)
      local atx = min(w - 294, max(x + 28, px(limit) + 18))
      box(atx, y, w - 75 - atx, a.lh, 0xffe1d9)
      text(atx + 7, y, w - 85 - atx, a.lh, b.error, c.alert, 1)
    end
  end
  minimap(a, visible)
end
local function status(a)
  local b, h, w = a.b, a.h, a.w
  local row, col = b:point(b:primary())
  box(0, h - 29, w, 29, c.blue)
  box(0, h - 29, 128, 29, c.sun)
  text(0, h - 29, 128, 29, "OpenBerlyx", c.ink, 1, "center")
  text(
    144,
    h - 29,
    w - 440,
    29,
    a.note or b.error or a:signature() or "LuaJIT   /   " .. a.p.dir,
    c.white,
    0
  )
  local mode = #b.cursors > 1 and #b.cursors .. " cursors" or (a.p.coverage and "Coverage" or "LuaJIT")
  text(
    w - 301,
    h - 29,
    282,
    29,
    mode .. "      Ln " .. row .. "    Col " .. (col + 1),
    c.white,
    1,
    "right"
  )
end
local function modal(x, y, w, h, label)
  box(x + 6, y + 6, w, h, c.ink, 4)
  box(x, y, w, h, c.ink, 4)
  box(x + 2, y + 2, w - 4, h - 4, c.paper, 3)
  box(x + 2, y + 2, w - 4, 39, c.blue)
  text(x + 16, y + 2, w - 88, 39, label, c.white, 1)
  text(x + w - 72, y + 2, 56, 39, "Esc", c.white, 0, "right")
end
local function list(a, m)
  local w, h = a.w, a.h
  local n = min(#m.items, m.small and 6 or 13, math.max(1, floor((h - 80) / 30)))
  local width = min(w - 38, m.menu and 312 or m.small and 295 or 670)
  local height = 51 + n * 30
  local x = min(w - width - 10, m.x or floor((w - width) / 2))
  local y = max(8, min(h - height - 20, m.y or 98))
  if m.small and y < m.y then
    y = max(8, m.y - height - a.lh - 3)
  end
  modal(x, y, width, height, m.title)
  hit(x + width - 76, y, 76, 40, function()
    a:close()
  end)
  m.first = max(1, min(m.index, max(m.first or 1, m.index - n + 1)))
  for j = 0, n - 1 do
    local k = m.first + j
    local v = m.items[k]
    local yy = y + 45 + j * 30
    if k == m.index then
      box(x + 5, yy, width - 10, 30, c.sun)
    end
    text(x + 16, yy, width - 28 - (v.key and 94 or 0), 30, v.label, c.ink, 1)
    text(x + width - 115, yy, 98, 30, v.key, c.dim, 0, "right")
    hit(x + 4, yy, width - 8, 30, function()
      a:pick(k)
    end)
  end
end
local function prompt(a, m)
  local w = min(650, a.w - 48)
  local x, y = floor((a.w - w) / 2), floor(a.h / 3)
  modal(x, y, w, 130, m.title)
  hit(x + w - 76, y, 76, 40, function()
    a:close()
  end)
  box(x + 16, y + 58, w - 129, 48, c.ice, 3)
  local s = m.s:sub(-floor((w - 160) / 11)) .. "|"
  text(x + 26, y + 58, w - 146, 48, s, c.ink, 4)
  button(x + w - 98, y + 58, 82, 48, "OK", function()
    a:accept()
  end, c.sun, c.ink)
end
local function console(a, m)
  local x, w = 23, a.w - 46
  local h = min(355, a.h - 95)
  local y = a.h - h - 38
  modal(x, y, w, h, m.title)
  hit(x + w - 76, y, 76, 40, function()
    a:close()
  end)
  box(x + 2, y + 41, w - 4, h - 43, c.ink)
  local cap = floor((w - 40) / 11)
  local out = {}
  for _, msg in ipairs(m.lines) do
    for s in (msg .. "\n"):gmatch("(.-)\n") do
      for i = 1, max(1, #s), cap do
        out[#out + 1] = s:sub(i, i + cap - 1)
      end
    end
  end
  local n = floor((h - 95) / 21)
  m.scroll = max(0, min(m.scroll or 0, #out - n))
  for i = 1, n do
    local s = out[max(0, #out - n - m.scroll) + i]
    local color = s and s:match("^FAIL") and 0xffad89 or s and s:match("^PASS") and 0x87eac5 or c.white
    text(x + 17, y + 45 + 21 * (i - 1), w - 30, 21, s, color, 4)
  end
  if m.shell then
    local line = a.busy and "Running...  Ctrl+C to interrupt" or "$ " .. m.s:sub(4 - cap) .. "|"
    text(x + 17, y + h - 45, w - 34, 36, line, c.sun, 4)
  else
    button(x + w - 116, y + h - 44, 100, 32, "Close", function()
      a:close()
    end, c.sun)
  end
end
function V.render(a)
  V.start()
  if a.preview then
    box(0, 0, a.w, a.h, c.paper)
    for _, cmd in ipairs(a.preview.commands or {}) do
      local item = { unpack(cmd) }
      item[3] = item[3] + 48
      _paint(unpack(item))
    end
    box(0, 0, a.w, 48, c.ink)
    text(
      20,
      0,
      a.w - 315,
      48,
      a.p.name .. "    /    " .. a.preview.mode .. "    /    OpenBerlyx",
      c.white,
      1
    )
    button(a.w - 175, 7, 156, 34, "Back to editor", function()
      a.preview = nil
    end, c.sun)
    return
  end
  box(0, 0, a.w, a.h, c.paper)
  toolbar(a)
  sidebar(a)
  tabs(a)
  editor(a)
  status(a)
  local m = a.modal
  if m then
    if not m.small then
      hits = {}
    end
    if m.items then
      list(a, m)
    elseif m.lines then
      console(a, m)
    else
      prompt(a, m)
    end
  end
end
function V.debugger(a, stack, index, watches, input, action)
  V.start()
  local f = stack[index]
  local b = a.p.files[f.file]
  local w, h = a.w, a.h
  box(0, 0, w, h, c.paper)
  box(0, 0, w, 50, c.blue)
  text(18, 0, w - 510, 50, "Paused    /    " .. f.file .. "    /    " .. f.line, c.white, 2)
  for i, k in ipairs({ "Continue", "Step in", "Step over", "Stop" }) do
    button(w - 480 + i * 114 - 114, 8, 107, 34, k, function()
      action(i)
    end, i == 1 and c.sun or c.deep, i == 1 and c.ink or c.white)
  end
  local cut = floor(w * 0.61)
  box(cut, 50, w - cut, h - 50, c.panel)
  local start = max(1, f.line - floor((h - 104) / 48))
  for i = start, min(#b.lines, start + floor((h - 102) / 24)) do
    local y = 64 + (i - start) * 24
    if i == f.line then
      box(0, y, cut, 24, c.sun)
    end
    text(9, y, 44, 24, tostring(i), c.dim, 0, "right")
    text(70, y, cut - 76, 24, b.lines[i].s, c.ink, 4)
  end
  local y = 62
  local function section(s)
    text(cut + 18, y, w - cut - 35, 28, s, c.blue, 1)
    y = y + 32
  end
  local function line(s)
    text(cut + 18, y, w - cut - 30, 23, s, c.ink, 4)
    y = y + 24
  end
  section("CALL STACK")
  for i, frame in ipairs(stack) do
    if i > 6 then
      break
    end
    if i == index then
      box(cut, y, w - cut, 24, c.sun)
    end
    line(frame.name .. "   " .. frame.file .. ":" .. frame.line)
    hit(cut, y - 24, w - cut, 24, function()
      action(5, i)
    end)
  end
  section("LOCALS")
  for i, s in ipairs(f.locals) do
    if i <= 5 then
      line(s)
    end
  end
  section("WATCH")
  for _, s in ipairs(watches) do
    if y < h - 92 then
      line(s .. "  =  " .. R.watch(f, s))
    end
  end
  box(cut + 12, h - 57, w - cut - 24, 41, c.white)
  text(
    cut + 22,
    h - 57,
    w - cut - 42,
    41,
    input == "" and "Type a watch and press Enter" or input .. "|",
    c.ink,
    input == "" and 0 or 4
  )
  text(17, h - 48, cut - 24, 44, "Esc   Stop      /      Ctrl+Enter   Continue", c.dim, 1)
end
return V
