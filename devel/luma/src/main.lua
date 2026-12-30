local A = require("luma.actions")
local P = require("luma.project")
local V = require("luma.view")
local B = require("luma.buffer")
local min, max, floor = math.min, math.max, math.floor
local a = setmetatable({ watches = {}, history = {}, last = {}, lh = 22 }, { __index = A })
local shortcuts = {
  s = "save",
  z = "undo",
  y = "redo",
  a = "all",
  x = "cut",
  c = "copy",
  v = "paste",
  d = "next",
  o = "open",
  p = "files",
  l = "line",
  n = "newfile",
  f = "search",
  h = "replace",
  r = "refs",
  g = "definition",
  q = "fix",
  i = "format",
  [" "] = "completion",
  [string.char(96)] = "terminal",
  ["\r"] = "run",
}
function A:resize(w, h)
  self.w, self.h = w, h
  self.side = w >= 865 and 204 or w >= 740 and 160 or 0
  self.x = self.side + 76
  self.rows = max(1, floor((h - 163) / self.lh))
  self.cols = max(4, min(104, floor((w - self.x - 83) / 11)))
  self.follow = true
end
function A:key(code, s, mask)
  local b, m = self.b, self.modal
  if m then
    if code == 27 then
      self:close()
      return
    end
    if m.items then
      if code == 258 or code == 259 then
        m.index = (m.index - 1 + (code == 258 and -1 or 1)) % #m.items + 1
        return
      elseif code == 13 or code == 9 then
        self:pick()
        return
      elseif not m.small then
        return
      else
        self:close()
      end
    elseif m.shell or m.fn then
      if code == 13 then
        self:accept()
      elseif m.shell and code == 499 and self.busy then
        self.pending = 82
      elseif m.shell and (code == 258 or code == 259) then
        m.pos = min(#self.history + 1, max(1, (m.pos or #self.history + 1) + (code == 258 and -1 or 1)))
        m.s = self.history[m.pos] or ""
      elseif code == 8 then
        m.s = m.s:sub(1, B.offset(m.s, B.length(m.s) - 1))
      elseif code == 518 and self.clip then
        m.s = m.s .. self.clip
      elseif #s > 0 and s:byte() >= 32 then
        m.s = m.s .. s
      end
      return
    else
      if code == 13 then
        self:close()
      end
      return
    end
  end
  self.note = nil
  self.follow = true
  if code >= 400 and code < 656 then
    self:command(shortcuts[string.char(code - 400)])
  elseif code == 261 then
    self:command("save")
  elseif code == 27 then
    self:command("single")
  elseif (code >= 256 and code <= 259) or (code >= 262 and code <= 265) then
    b:move(code, mask % 2 == 1)
    local row = b:point(b:primary())
    for n in pairs(b.fold) do
      if row > n and row <= (b.lines[n].finish or n) then
        b.fold[n] = nil
      end
    end
  elseif code == 8 or code == 13 or code == 260 or code == 9 or (#s > 0 and s:byte() >= 32) then
    b:input(s, code, true)
    if s:match("^[%a_%.]$") then
      self:complete(true)
    end
  end
end
function A:pointer(k, x, y, mask)
  local m, b = self.modal, self.b
  if k == 4 then
    self.drag = nil
    return
  end
  if k == 2 then
    self.drag = nil
    -- Suggestions let clicks pass through to the editor.
    if V.click(x, y) then
      if m and m.small and self.modal == m then
        self:close()
      end
      return
    end
    if m then
      self:close()
      if not m.small then
        return
      end
    end
  end
  if k == 3 and not self.drag then
    return
  end
  if k == 2 and (x < self.side or y < 126 or y >= self.h - 29) then
    return
  end
  local i = self.visible[max(1, min(#self.visible, b.top + floor((y - 130) / self.lh)))]
  local col = max(0, b.left + floor((x - self.x + 5) / 11))
  local at = b:pos(i, col)
  if k == 2 then
    self.note = nil
    if x < self.x - 33 then
      b.bp[i] = not b.bp[i] and true or nil
      return
    end
    if x < self.x and b.lines[i].finish then
      b.fold[i] = not b.fold[i]
      return
    end
    if mask >= 2 then
      b.cursors[#b.cursors + 1] = { at, at }
    else
      b:seek(at, mask % 2 == 1)
    end
    self.drag = { i, col }
  elseif self.column then
    b:rectangle(self.drag[1], self.drag[2], i, col)
  else
    b.cursors[#b.cursors][1] = at
  end
end
function A:event(k, w, h, x, y, code, flags, mask, accent, s)
  if k == 1 then
    self:resize(w, h)
  end
  if k == 8 then
    self:finish()
    return
  end
  if k == 7 then
    self.preview = nil
    self:command("quit")
    return
  end
  if self.preview then
    local r = self.preview
    if code == 27 or (k == 2 and y < 48 and x >= w - 175) then
      self.preview = nil
    elseif not r:resume(k, w, h - 48, x, y - 48, code, flags, 0, accent, s) then
      self.preview = nil
      self:console("Output", r.lines)
    end
    return
  end
  if k == 5 then
    self:key(code, s, mask)
  elseif k == 6 then
    if self.modal then
      local m = self.modal
      if m.items then
        m.index = min(#m.items, max(1, m.index + code))
      else
        m.scroll = max(0, (m.scroll or 0) - code * 3)
      end
    elseif x < self.side then
      self.fileTop = min(#self.p.names, max(1, (self.fileTop or 1) + code))
    else
      self.b.top = max(1, self.b.top + code * 3)
    end
  elseif k >= 2 and k <= 4 then
    self:pointer(k, x, y, mask)
  end
end
local function init()
  local exists = false
  for _, name in ipairs(_listdir("/Home")) do
    if name == "Counter" then
      exists = true
    end
  end
  a:open("Counter", not exists)
end
local ok, err = pcall(init)
if not ok then
  a.p = setmetatable({ dir = "/Home", name = "Home", files = {}, names = {} }, P)
  a:focus(a.p:add("untitled.lua", ""))
  a.b.saved = ""
  a.note = tostring(err)
end
while true do
  local ev = { _receive(a.pending or 0, a.payload or "") }
  a.pending, a.payload = nil, nil
  local ok, err = pcall(a.event, a, unpack(ev))
  if not ok then
    a.note = tostring(err):gsub("^.-:%d+: ", "")
    a.preview = nil
    a:close()
  end
  if a.pending == 80 then
    a.shellLog = a.last
  end
  if a.w then
    V.render(a)
  end
end
