-- A preview runs in a coroutine with a private module cache and widget tree.
-- Like the OpenBerlyx shell this is a trusted-code environment, not a sandbox.
local R = {}
R.__index = R
function R.new(project, mode, pause)
  local r = setmetatable(
    { p = project, mode = mode, pause = pause, lines = {}, hits = {}, tests = {}, draw = {}, loaded = {} },
    R
  )
  local env = setmetatable({}, { __index = _G })
  r.env = env
  env._G = env
  function env.print(...)
    local p = {}
    for i = 1, select("#", ...) do
      p[i] = tostring(select(i, ...))
    end
    r.lines[#r.lines + 1] = table.concat(p, "    ")
    if #r.lines > 200 then
      table.remove(r.lines, 1)
    end
  end
  function env._paint(...)
    if #r.draw < 930 then
      r.draw[#r.draw + 1] = { ... }
    end
  end
  function env._receive(a)
    if mode == "test" then
      error("ui.run is only available in a preview")
    end
    if a == 70 then
      error("Preview closed", 0)
    end
    local commands = r.draw
    r.draw = {}
    return coroutine.yield(commands)
  end
  env.ui = setfenv(assert(loadstring(require("luma.widgets"), "@/ob.lua")), env)()
  function env.require(name)
    local f = project.files[name .. ".lua"]
    if not f then
      return require(name)
    end
    if r.loaded[name] == nil then
      r.loaded[name] = true
      local value = r:compile(f)(name)
      if value ~= nil then
        r.loaded[name] = value
      end
    end
    return r.loaded[name]
  end
  function env.test(name, fn)
    r.tests[#r.tests + 1] = { name, fn }
  end
  if mode == "debug" then
    r.step = true
    for _, b in pairs(project.files) do
      if next(b.bp) then
        r.step = false
      end
    end
  end
  r.co = coroutine.create(function()
    if mode == "test" then
      r:run_tests()
    else
      r:compile(assert(project.files["main.lua"], "Missing main.lua"))()
    end
  end)
  return r
end
function R:compile(b)
  return setfenv(assert(loadstring(b.text, "@" .. b.name)), self.env)
end
function R:run_tests()
  for _, name in ipairs(self.p.names) do
    if name:match("_test%.lua$") then
      self:compile(self.p.files[name])()
    end
  end
  local success = 0
  for _, case in ipairs(self.tests) do
    local ok, err = pcall(case[2])
    if ok then
      success = success + 1
    end
    self.env.print((ok and "PASS   " or "FAIL   ") .. case[1])
    if not ok then
      self.env.print(err)
    end
  end
  self.env.print(("%d of %d passed"):format(success, #self.tests))
  self.p.coverage = self.hits
end
local function value(v)
  if type(v) == "string" then
    return ('"%s"'):format(v:sub(1, 35))
  end
  if type(v) == "table" then
    return "table"
  end
  return tostring(v)
end
function R.watch(frame, s)
  local fn, err = loadstring("return " .. s, "=watch")
  if not fn then
    return err
  end
  local ok, v = pcall(setfenv(fn, frame.variables))
  return ok and value(v) or tostring(v)
end
function R:hook()
  local limit = 0
  return function(event, line)
    if event == "count" then
      limit = limit + 1
      if limit > 250 then
        error("Preview instruction limit", 0)
      end
      return
    end
    local info = debug.getinfo(2, "S")
    local filename = info.source:sub(2)
    local b = self.p.files[filename]
    if not b then
      return
    end
    self.hits[filename] = self.hits[filename] or {}
    self.hits[filename][line] = true
    if self.mode ~= "debug" or not (self.step or b.bp[line]) then
      return
    end
    local stack = {}
    for level = 2, 40 do
      local f = debug.getinfo(level, "nSlf")
      if not f then
        break
      end
      local file = f.source:sub(2)
      if self.p.files[file] then
        local vars, locals = {}, {}
        for i = 1, 80 do
          local k, v = debug.getupvalue(f.func, i)
          if not k then
            break
          end
          vars[k] = v
        end
        for i = 1, 80 do
          local k, v = debug.getlocal(level, i)
          if not k then
            break
          end
          if k:sub(1, 1) ~= "(" then
            vars[k] = v
            locals[#locals + 1] = k .. " = " .. value(v)
          end
        end
        stack[#stack + 1] = {
          file = file,
          line = f.currentline,
          name = f.name or "<chunk>",
          locals = locals,
          variables = setmetatable(vars, { __index = self.env }),
        }
      end
    end
    if self.step == "over" and self.depth < #stack and not b.bp[line] then
      return
    end
    self.step = self.pause(stack)
    self.depth = #stack
    if self.step == "stop" then
      error("Debugging stopped", 0)
    end
  end
end
function R:resume(...)
  local tracing = self.mode ~= "run"
  local enabled = jit.status()
  if tracing then
    jit.off()
    jit.flush()
  end
  debug.sethook(self:hook(), tracing and "l" or "", 10000)
  local ok, result = coroutine.resume(self.co, ...)
  debug.sethook()
  if enabled and tracing then
    jit.on()
  end
  if not ok then
    self.env.print(result)
  end
  if coroutine.status(self.co) == "dead" then
    return false
  end
  self.commands = result
  return true
end
return R
