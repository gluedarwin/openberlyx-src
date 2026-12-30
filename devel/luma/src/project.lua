local Buffer = require("luma.buffer")
local P = {}
P.__index = P
local main = [=[-- A small counter for OpenBerlyx
local tally = require("tally")
local count = 0

local display = ui.label {
  text = "0", style = ui.title, align = "center"
}
local add = ui.button {
  text = "Count one", height = 54, primary = true
}

local function increment()
  count = tally.next(count)
  display.text = tostring(count)
end

add:on("clicked", increment)
ui.run(ui.column {
  pad = 32, gap = 18,
  display, add
})
]=]
local helper = [=[local tally = {}

function tally.next(value)
  return value + 1
end

return tally
]=]
local tests = [=[local tally = require("tally")

test("First click", function()
  assert(tally.next(0) == 1)
end)

test("Carry a digit", function()
  assert(tally.next(9) == 10)
end)
]=]
function P.ident(s)
  return s:match("^[%a_][%w_]*$") and not Buffer.keywords[s]
end
function P.valid(s)
  return #s <= 35 and s:match("^[%a%d][%w_%-]*$")
end
local function read(path)
  local f = io.open(path, "rb")
  if f then
    local src = f:read("*a")
    f:close()
    return src
  end
end
function P.write(path, src)
  local tmp = path .. ".part"
  if read(tmp) then
    return nil, "Temporary file exists. Check " .. tmp
  end
  local file, err = io.open(tmp, "wb")
  if not file then
    return nil, err
  end
  local written = file:write(src)
  if file:close() and written and os.rename(tmp, path) then
    return true
  end
  os.remove(tmp)
  return nil, "Could not write " .. path
end
function P.open(name, new)
  assert(P.valid(name), "Use a short project name with letters, digits, - or _")
  local p = setmetatable({ name = name, dir = "/Home/" .. name, files = {}, names = {} }, P)
  if new then
    assert(_mkdir(p.dir), "Project exists or cannot create " .. p.dir)
  end
  for _, filename in ipairs(_listdir(p.dir)) do
    if filename:match("%.lua$") then
      local src = assert(read(p.dir .. "/" .. filename), "Cannot read " .. filename)
      p:add(filename, src, true)
    end
  end
  if new then
    p:add("main.lua", main)
    p:add("tally.lua", helper)
    p:add("tally_test.lua", tests)
    p:save()
  end
  assert(#p.names > 0, "No Lua source files in " .. p.dir)
  p.active = p.files["main.lua"] or p.files[p.names[1]]
  return p
end
function P:add(name, src, existing)
  assert(not self.files[name], "File already open")
  local b = Buffer.new(name, src)
  if not existing then
    b.saved = nil
  end
  self.files[name] = b
  table.insert(self.names, name)
  table.sort(self.names)
  self.active = b
  return b
end
function P:dirty()
  for _, b in pairs(self.files) do
    if b.text ~= b.saved then
      return true
    end
  end
end
function P:save()
  for name, b in pairs(self.files) do
    if b.text ~= b.saved then
      local path = self.dir .. "/" .. name
      assert(read(path) == b.saved, "Disk version changed. Reload or rename before saving " .. name)
      assert(P.write(path, b.text))
      b.saved = b.text
    end
  end
end
local function module(name)
  return name:match("^([%a_][%w_]*)%.lua$")
end
function P:filename(s)
  local name = s:gsub("%.lua$", "") .. ".lua"
  assert(#name <= 42 and module(name), "Use a Lua identifier for the filename")
  assert(not self.files[name] and not read(self.dir .. "/" .. name), "File already exists")
  return name
end
function P:rename(name)
  name = self:filename(name)
  self:save()
  local b = self.active
  local old = b.name
  assert(os.rename(self.dir .. "/" .. old, self.dir .. "/" .. name))
  self.files[old], self.files[name] = nil, b
  b.name = name
  for i, v in ipairs(self.names) do
    if v == old then
      self.names[i] = name
    end
  end
  table.sort(self.names)
  if module(old) then
    for _, other in pairs(self.files) do
      local src = other.text:gsub(
        "(%f[%w_]require%s*%(?%s*['\"])" .. module(old) .. "(['\"])",
        "%1" .. module(name) .. "%2"
      )
      if src ~= other.text then
        other:set(src, other:primary())
      end
    end
  end
end
function P:matches(needle, symbol)
  assert(#needle > 0, "Select a name or enter text first")
  local hits = {}
  local target
  if symbol and self.active then
    local pos = self.active:primary()
    for _, t in ipairs(self.active.tokens) do
      if t.w == needle and t.at <= pos and pos <= t.at + #t.w then
        target = t
        break
      end
    end
  end
  for _, name in ipairs(self.names) do
    local b = self.files[name]
    local function hit(a, z, def)
      local line = b:point(a)
      hits[#hits + 1] = {
        b = b,
        a = a,
        z = z,
        def = def,
        line = line,
        label = name .. "  /  " .. line .. "    " .. b.lines[line].s:gsub("^%s+", ""),
      }
    end
    if symbol then
      for _, t in ipairs(b.tokens) do
        if
          t.kind == "name"
          and t.w == needle
          and (not target or (target.binding == t.binding and target.owner == t.owner))
        then
          hit(t.at, t.at + #needle, t.def)
        end
      end
    else
      local i = 1
      while true do
        local a, z = b.text:find(needle, i, true)
        if not a then
          break
        end
        hit(a - 1, z)
        i = z + 1
      end
    end
  end
  return hits
end
function P.replace(hits, text)
  local map = {}
  for _, h in ipairs(hits) do
    map[h.b] = map[h.b] or {}
    table.insert(map[h.b], { h.a, h.z, text })
  end
  for b, edits in pairs(map) do
    b:change(edits)
    b:seek(edits[1][1])
  end
end
function P:import(name)
  local b = self.active
  assert(
    P.ident(name) and self.files[name .. ".lua"] and self.files[name .. ".lua"] ~= b,
    "No matching project module"
  )
  local line = "local " .. name .. ' = require("' .. name .. '")' .. "\n"
  if b.text:match("local%s+" .. name .. "%s*=") then
    return
  end
  b:set(line .. b.text, b:primary() + #line)
end
function P:imports()
  local b = self.active
  local used = {}
  for _, t in ipairs(b.tokens) do
    if t.kind == "name" and not t.member then
      used[t.w] = (used[t.w] or 0) + 1
    end
  end
  local text = b.text:gsub(
    "local +([%a_][%w_]*) *= *require *%( *[\"']([%w_]+)[\"'] *%) *\n",
    function(n, m)
      if used[n] == 1 and n == m and self.files[m .. ".lua"] then
        return ""
      end
    end
  )
  if text ~= b.text then
    b:set(text, b:primary())
  end
  for name in pairs(used) do
    if
      b.text:find("%f[%w_]" .. name .. "%.")
      and self.files[name .. ".lua"]
      and self.files[name .. ".lua"] ~= b
    then
      self:import(name)
    end
  end
end
function P:extract(signature)
  local name, args = signature:match("^([%a_][%w_]*)%(([%w_, ]*)%)$")
  if not name then
    name, args = signature, ""
  end
  assert(P.ident(name), "Use a function name, optionally with arguments")
  local b = self.active
  local s, a, z = b:selected()
  assert(#s > 0, "Select statements first")
  local block = "local function "
    .. name
    .. "("
    .. args
    .. ")\n  "
    .. s:gsub("\n", "\n  ")
    .. "\nend\n"
    .. name
    .. "("
    .. args
    .. ")"
  local src = b.text:sub(1, a) .. block .. b.text:sub(z + 1)
  assert(loadstring(src, "@" .. b.name))
  b:change({ { a, z, block } })
  b:format()
end
local function quote(s)
  return '"' .. s:gsub('[%c\\"]', function(c)
    return ("\\u%04x"):format(c:byte())
  end) .. '"'
end
function P:build(version)
  assert(self.files["main.lua"], "Missing main.lua")
  assert(version:match("^%d+%.%d+%.%d+$"), "Version should look like 1.0.0")
  self:save()
  local modules, script = {}, {}
  for _, name in ipairs(self.names) do
    if name ~= "main.lua" and not name:match("_test%.lua$") then
      local key = assert(module(name), "Invalid Lua module filename")
      local src = self.files[name].text
      assert(loadstring(src, "@" .. name))
      modules[#modules + 1] = quote(key) .. ":" .. quote(src)
      script[#script + 1] = "package.preload[" .. quote(key) .. "] = function(...)\n" .. src .. "\nend\n"
    end
  end
  local entry = self.files["main.lua"].text
  script[#script + 1] = entry
  local app = table.concat(script)
  assert(loadstring(app, "@bundle"))
  local manifest = '{"format":"ob-lua-1","name":'
    .. quote(self.name)
    .. ',"version":'
    .. quote(version)
    .. ',"main":'
    .. quote(entry)
    .. ',"modules":{'
    .. table.concat(modules, ",")
    .. "}}"
  local base = "/Home/" .. self.name
  assert(P.write(base .. ".obfix", manifest))
  assert(P.write(base .. ".lua", app))
  return base
end
function P:conflict(which)
  local b = self.active
  local a, z, ours, theirs = b.text:find("<<<<<<<[^\n]*\n(.-)=======\n(.-)>>>>>>>[^\n]*\n?")
  assert(a, "No conflict in this file")
  if not which then
    return ours, theirs, a
  end
  b:change({ { a - 1, z, which == 1 and ours or which == 2 and theirs or ours .. theirs } })
end
return P
