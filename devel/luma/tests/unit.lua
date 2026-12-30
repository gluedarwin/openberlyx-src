-- Headless unit tests. The UI and OS integration are checked separately in QEMU.
for _, name in ipairs({ "buffer", "project", "runtime", "view", "actions" }) do
  package.preload["luma." .. name] = assert(loadfile("src/" .. name .. ".lua"))
end
package.preload["luma.widgets"] = function()
  local f = assert(io.open("vendor/ob.lua"))
  local s = f:read("*a")
  f:close()
  return s
end
_measure = function(s)
  return #s * 11
end
local B = require("luma.buffer")
local P = require("luma.project")
local R = require("luma.runtime")
local b = B.new("m.lua", "local x = 1\nlocal y = 2")
b:rectangle(1, 6, 2, 7)
b:input("name")
assert(b.text == "local name = 1\nlocal name = 2")
b:history()
assert(b.lines[1].s == "local x = 1")
b:history(true)
assert(b.lines[2].s == "local name = 2")
b:set("-- abc\nfunction f()\nreturn 'ok'\nend")
assert(b.lines[2].finish == 4 and #b.outline == 1)
b:format()
assert(b.lines[3].s == "  return 'ok'")
b:set("a日ñ")
b:seek(#b.text)
b:input("", 8)
assert(b.text == "a日")
b:input("", 8)
assert(b.text == "a")
b:input("(", 0, true)
assert(b.pairs[1] == 2 and not b.error)
b:input(")", 0, true)
assert(b:primary() == 3)
local data = {}
local write = P.write
P.write = function(path, s)
  data[path] = s
  return true
end
_mkdir = function()
  return true
end
_listdir = function()
  return {}
end
local p = P.open("Counter", true)
local base = p:build("1.0.0")
assert(data[base .. ".obfix"]:match("ob%-lua%-1") and loadstring(data[base .. ".lua"]))
P.write = write
local r = R.new(p, "test")
assert(not r:resume())
assert(r.lines[#r.lines] == "2 of 2 passed", table.concat(r.lines, "\n"))
assert(p.coverage["tally.lua"][4])
local pauses = 0
p.active.bp[14] = true
r = R.new(p, "debug", function(stack)
  pauses = pauses + 1
  assert(stack[1].line == 14)
  assert(R.watch(stack[1], "count + 1") == "2")
end)
assert(r:resume())
assert(r:resume(1, 900, 540, 0, 0, 0, 0, 0, 0, ""))
assert(r:resume(2, 900, 540, 500, 485, 0, 0, 0, 0, ""))
assert(r:resume(4, 900, 540, 500, 485, 0, 0, 0, 0, ""))
assert(pauses == 1, "Expected one breakpoint, got " .. pauses .. " / " .. table.concat(r.lines, ","))
local m = p:add("example.lua", "-- user\nlocal user = 'user'\nprint(user)", true)
local hits = p:matches("user", true)
assert(#hits == 2)
P.replace(hits, "member")
assert(m.text == "-- user\nlocal member = 'user'\nprint(member)")
m:set("local number = 3\nlocal function sum(number)\n return number+number\nend\nprint(number)")
m:seek(7)
assert(#p:matches("number", true) == 2)
m:seek(m:pos(3, 10))
assert(#p:matches("number", true) == 3)
m:set("tally.next(0)")
p:imports()
assert(m.text:match("local tally = require"))
m:set("<<<<<<< HEAD\none\n=======\ntwo\n>>>>>>> theirs\n")
p:conflict(2)
assert(m.text == "two\n")
m:set("print(1)")
m.cursors = { { 8, 0 } }
p:extract("log")
assert(m.text:match("local function log%(%).*end\nlog%(%)"))
print(
  "PASS buffers, project, packaging, GUI callbacks, watches, tests, coverage, refactoring and conflict edits"
)
