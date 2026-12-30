local B = require("luma.buffer")
local P = require("luma.project")
local R = require("luma.runtime")
local V = require("luma.view")
local A = {}
A.menus = {
  {
    "File",
    { "New project", "newproject" },
    { "Open project", "open", "Ctrl+O" },
    { "New file", "newfile", "Ctrl+N" },
    { "Rename file", "renamefile" },
    { "Save all", "save", "Ctrl+S" },
    { "Reload from disk", "reload" },
    { "Build source package", "build" },
    { "Install with Fix", "install" },
    { "Close", "quit" },
  },
  {
    "Edit",
    { "Undo", "undo", "Ctrl+Z" },
    { "Redo", "redo", "Ctrl+Y" },
    { "Cut", "cut", "Ctrl+X" },
    { "Copy", "copy", "Ctrl+C" },
    { "Paste", "paste", "Ctrl+V" },
    { "Select all", "all", "Ctrl+A" },
    { "Add next occurrence", "next", "Ctrl+D" },
    { "Column selection", "column" },
    { "Single cursor", "single", "Esc" },
  },
  {
    "Search",
    { "Find in project", "search", "Ctrl+F" },
    { "Replace in project", "replace", "Ctrl+H" },
    { "Go to definition", "definition", "Ctrl+G" },
    { "Find references", "refs", "Ctrl+R" },
    { "Go to line", "line", "Ctrl+L" },
    { "Symbol outline", "outline" },
    { "Switch file", "files", "Ctrl+P" },
  },
  {
    "Code",
    { "Complete", "completion", "Ctrl+Space" },
    { "Quick fixes", "fix", "Ctrl+Q" },
    { "Format indentation", "format", "Ctrl+I" },
    { "Organize imports", "imports" },
    { "Rename symbol", "rename" },
    { "Extract function", "extract" },
    { "Toggle fold", "fold" },
    { "Toggle breakpoint", "breakpoint" },
    { "Watches", "watch" },
    { "Run", "run", "Ctrl+Enter" },
    { "Debug", "debug" },
    { "Tests and coverage", "test" },
    { "Hide coverage", "clearcover" },
  },
  {
    "Git",
    { "Status", "status" },
    { "Initialize repository", "init" },
    { "Changes", "diff" },
    { "Stage all", "stage" },
    { "Commit staged", "commit" },
    { "Set author identity", "author" },
    { "Recent commits", "log" },
    { "Connect origin", "origin" },
    { "Clone into /Home", "clone" },
    { "Pull and reload", "pull" },
    { "Push branch", "push" },
    { "Resolve conflict", "resolve" },
  },
  { "Shell", { "Terminal", "terminal", "Ctrl+~" }, { "Last output", "output" }, { "Stop command", "stop" } },
}
function A:close()
  self.modal = nil
  self.menuIndex = nil
end
function A:ask(title, fn, initial)
  self:close()
  self.modal = { title = title, s = initial or "", fn = fn }
end
function A:choose(title, items)
  assert(#items > 0, "No matches")
  self:close()
  self.modal = { title = title, index = 1, items = items }
  return self.modal
end
function A:menu(i)
  local menu = self.menus[i]
  local items = {}
  for j = 2, #menu do
    local item = menu[j]
    items[#items + 1] = {
      label = item[1],
      key = item[3],
      fn = function()
        self:command(item[2])
      end,
    }
  end
  local m = self:choose(menu[1], items)
  self.menuIndex = i
  m.menu, m.x, m.y = true, menu.x, 49
end
function A:pick(i)
  local m = self.modal
  local item = m.items[i or m.index]
  self:close()
  item.fn()
end
function A:accept()
  local m = self.modal
  if m.shell then
    if not self.busy and #m.s > 0 then
      self:execute(m.s)
    end
  else
    self:close()
    m.fn(m.s)
  end
end
function A:focus(b, at, z)
  self.p.active, self.b, self.follow = b, b, true
  self.note = nil
  if at then
    b.fold = {}
    b.cursors = { { z or at, at } }
  end
  for i, name in ipairs(self.p.names) do
    if name == b.name then
      self.fileTop = math.max(1, i - 2)
    end
  end
end
function A:open(name, new)
  assert(not self.busy, "Wait for the command to finish")
  assert(not self.p or not self.p:dirty(), "Save your changes before switching projects")
  self.p = P.open(name, new)
  self:focus(self.p.active)
end
function A:console(title, lines, shell)
  self:close()
  self.last = lines
  self.modal = { title = title, lines = lines, shell = shell, s = "" }
end
local function quote(s)
  return "'" .. s:gsub("'", "'\\''") .. "'"
end
function A:execute(cmd, after, home)
  assert(not self.busy, "A command is running")
  local dir = home and "/Home" or self.p.dir
  local full = "cd " .. quote(dir) .. " && " .. cmd
  assert(#full < 510, "Command too long")
  self.pending, self.payload, self.after, self.busy = 80, full, after, true
  self.history[#self.history + 1] = cmd
  self:console("Terminal   /   " .. dir, { "$ " .. cmd }, true)
end
function A:finish()
  self.busy = false
  local s = _command_output():gsub("\27%[[%d;]*%a", ""):gsub("%?%[K", "")
  local exit = s:match("berlyx%-utils exit (%d+)")
  local lines = self.shellLog or self.last
  for line in s:gmatch("[^\n]+") do
    lines[#lines + 1] = line
  end
  if #lines == 1 then
    lines[2] = "Done"
  end
  self.last, self.shellLog = lines, nil
  self.note = exit and ("Command exited with " .. exit) or "Command finished"
  local after = self.after
  self.after = nil
  if after and not exit then
    after()
  end
end
local function remote(url)
  local host, repo = url:match("^https://([%w%.%-]+)/([~%w%./_%-]+)$")
  assert(
    host
      and repo
      and (
        { ["github.com"] = 1, ["gitlab.com"] = 1, ["codeberg.org"] = 1, ["git.sr.ht"] = 1, ["bitbucket.org"] = 1 }
      )[host],
    "Use a public HTTPS repository URL on GitHub, GitLab, Codeberg, SourceHut or Bitbucket"
  )
  return quote(url)
end
local git = {
  init = "init --template= -b main",
  status = "status --short --branch",
  diff = "diff",
  stage = "add -A",
  log = "log --oneline -12",
  push = "push -u origin HEAD",
}
local signatures = {
  ["ui.run"] = "ui.run(root)",
  ["ui.box"] = "ui.box(x, y, width, height, color, radius)",
  ["ui.text"] = "ui.text(x, y, width, height, color, style, text, align)",
  ["ui.measure"] = "ui.measure(text, style)",
  ["ui.popup"] = "ui.popup(widget)",
  ["ui.button"] = "ui.button { text, clicked, primary, height }",
  ["ui.label"] = "ui.label { text, style, align }",
  ["ui.entry"] = "ui.entry { text, hint, changed }",
  ["ui.column"] = "ui.column { pad, gap, children... }",
  ["ui.row"] = "ui.row { pad, gap, children... }",
  ["ui.canvas"] = "ui.canvas { render, key, pointer }",
  ["ui.slider"] = "ui.slider { value, changed }",
  ["ui.toggle"] = "ui.toggle { text, value, changed }",
  ["ui.progress"] = "ui.progress { value }",
  ["ui.invalidate"] = "ui.invalidate()",
  ["require"] = "require(module)",
  ["print"] = "print(values...)",
  ["test"] = "test(name, callback)",
  ["assert"] = "assert(condition, message)",
  ["tostring"] = "tostring(value)",
  ["tonumber"] = "tonumber(value, base)",
  ["pairs"] = "pairs(table)",
  ["ipairs"] = "ipairs(array)",
  ["table.insert"] = "table.insert(list, position, value)",
  ["string.format"] = "string.format(pattern, values...)",
}
function A:signature()
  local b = self.b
  local before = b.text:sub(1, b:primary())
  local fn = before:match("([%w_%.:]+)%s*[%({][^%)}%(]*$")
  if not fn then
    return
  end
  if signatures[fn] then
    return signatures[fn]
  end
  for _, file in pairs(self.p.files) do
    local signature = file.text:match("function%s+(" .. fn:gsub("%.", "%%.") .. "%s*%b())")
    if signature then
      return signature
    end
  end
end
function A:complete(auto)
  local b = self.b
  if #b.cursors ~= 1 then
    return
  end
  local prefix = b.text:sub(1, b:primary()):match("[%w_%.]*$")
  if auto and #prefix < 2 then
    return
  end
  local names, items = {}, {}
  local function offer(k, import)
    if names[k] or k:sub(1, #prefix) ~= prefix or (auto and k == prefix) then
      return
    end
    names[k] = true
    items[#items + 1] = {
      label = k,
      fn = function()
        b:input(k:sub(#prefix + 1))
        if import then
          self.p:import(import)
        end
        self.follow = true
      end,
    }
  end
  for k in pairs(signatures) do
    offer(k)
  end
  for k in pairs(B.keywords) do
    offer(k)
  end
  for _, t in ipairs(b.tokens) do
    if t.kind == "name" and not self.p.files[t.w .. ".lua"] then
      offer(t.w)
    end
  end
  for name, file in pairs(self.p.files) do
    local mod = name:match("^([%w_]+)%.lua$")
    if mod and mod ~= "main" and not mod:match("_test$") and file ~= b then
      offer(mod, mod)
      for fn in file.text:gmatch("function%s+" .. mod .. "%.([%w_]+)") do
        offer(mod .. "." .. fn, mod)
      end
    end
  end
  if #items == 0 and auto then
    return
  end
  table.sort(items, function(l, r)
    return l.label < r.label
  end)
  local m = self:choose("Complete", items)
  m.small, m.x, m.y = true, self.cx or self.x, (self.cy or 134) + self.lh
end
function A:results(s, symbol, definition)
  local hits = self.p:matches(s, symbol)
  local items = {}
  for _, h in ipairs(hits) do
    if not definition or h.def then
      items[#items + 1] = {
        label = h.label,
        fn = function()
          self:focus(h.b, h.a, h.z)
        end,
      }
    end
  end
  if definition and #items > 0 then
    items[1].fn()
    return
  end
  self:choose(#items .. " matches   /   " .. s, items)
end
function A:replace(s, symbol)
  local hits = self.p:matches(s, symbol)
  assert(#hits > 0, "No matches")
  self:ask((symbol and "Rename " or "Replace ") .. s .. " in " .. #hits .. " places", function(v)
    assert(not symbol or P.ident(v), "Expected a Lua name")
    local function apply()
      P.replace(hits, v)
      self.note = #hits .. " edits. Review before saving."
    end
    local items = { { label = "Apply all   /   " .. s .. "   ->   " .. v, fn = apply } }
    for _, h in ipairs(hits) do
      items[#items + 1] = {
        label = h.label,
        fn = function()
          self:focus(h.b, h.a, h.z)
        end,
      }
    end
    self:choose("Review project matches", items)
  end)
end
function A:pause(stack)
  local input, index, choice = "", 1, nil
  local function action(i, j)
    if i == 5 then
      index = j
    else
      choice = ({ "continue", "in", "over", "stop" })[i]
    end
  end
  while not choice do
    V.debugger(self, stack, index, self.watches, input, action)
    local k, w, h, x, y, code, _, _, _, s = _receive()
    if k == 1 then
      self:resize(w, h)
    elseif k == 2 then
      V.click(x, y)
    elseif k == 7 or (k == 5 and code == 27) then
      choice = "stop"
    elseif k == 5 then
      if code == 413 then
        choice = "continue"
      elseif code == 13 and #input > 0 then
        table.insert(self.watches, input)
        input = ""
      elseif code == 8 then
        input = input:sub(1, -2)
      elseif #s > 0 and s:byte() >= 32 then
        input = input .. s
      end
    end
  end
  if choice ~= "continue" then
    return choice
  end
end
function A:run(mode)
  assert(not self.busy, "Finish the shell command first")
  local r = R.new(self.p, mode, function(stack)
    return self:pause(stack)
  end)
  self.preview = r
  if r:resume() and r:resume(1, self.w, self.h - 48, 0, 0, 0, 0, 0, 0x2441bc, "") then
    self.last = r.lines
  else
    self.preview = nil
    self:console(mode == "test" and "Tests   /   green marks show executed lines" or "Output", r.lines)
  end
end
function A:command(cmd)
  local p, b = self.p, self.b
  local function ask(s, fn, v)
    self:ask(s, fn, v)
  end
  local function exec(s, after)
    self:execute("git " .. s, after)
  end
  local i = b:point(b:primary())
  self.note = nil
  self.follow = true
  if cmd == "newproject" then
    ask("New project in /Home", function(n)
      self:open(n, true)
    end)
  elseif cmd == "open" then
    local items = {}
    for _, n in ipairs(_listdir("/Home")) do
      if P.valid(n) then
        for _, name in ipairs(_listdir("/Home/" .. n)) do
          if name:match("%.lua$") then
            items[#items + 1] = {
              label = n,
              fn = function()
                self:open(n)
              end,
            }
            break
          end
        end
      end
    end
    self:choose("Open project   /   Home", items)
  elseif cmd == "reload" then
    self:open(p.name)
  elseif cmd == "newfile" then
    ask("New Lua file", function(n)
      self:focus(p:add(p:filename(n), ""))
    end)
  elseif cmd == "renamefile" then
    ask("Rename " .. b.name, function(n)
      p:rename(n)
    end, b.name:gsub("%.lua$", ""))
  elseif cmd == "save" then
    p:save()
    self.note = "Saved   /   " .. p.dir
  elseif cmd == "quit" then
    assert(not self.busy, "Stop the shell command before closing")
    if p:dirty() then
      self:choose(
        "Unsaved changes",
        {
          {
            label = "Save and close",
            fn = function()
              p:save()
              self.pending = 70
            end,
          },
          {
            label = "Discard and close",
            fn = function()
              self.pending = 70
            end,
          },
        }
      )
    else
      self.pending = 70
    end
  elseif cmd == "undo" or cmd == "redo" then
    b:history(cmd == "redo")
  elseif cmd == "cut" or cmd == "copy" then
    self.clip = b:selected()
    if cmd == "cut" and #self.clip > 0 then
      b:input("")
    end
  elseif cmd == "paste" then
    if self.clip then
      b:input(self.clip)
    end
  elseif cmd == "all" then
    b.cursors = { { #b.text, 0 } }
  elseif cmd == "single" then
    b:seek(b:primary())
    self.column = false
  elseif cmd == "next" then
    local s, a, z = b:selected()
    if s == "" then
      s, a, z = b:word()
      b.cursors = { { z, a } }
    end
    assert(#s > 0, "Select text first")
    local first, last = b.text:find(s, z + 1, true)
    assert(first, "No more matches in this file")
    b.cursors[#b.cursors + 1] = { last, first - 1 }
  elseif cmd == "column" then
    self.column = not self.column
  elseif cmd == "search" or cmd == "replace" then
    ask("Find in all Lua files", function(s)
      if cmd == "search" then
        self:results(s)
      else
        self:replace(s)
      end
    end, b:selected())
  elseif cmd == "definition" or cmd == "refs" then
    self:results(b:word(), true, cmd == "definition")
  elseif cmd == "rename" then
    self:replace(b:word(), true)
  elseif cmd == "line" then
    ask("Go to line", function(s)
      self:focus(b, b:pos(math.floor(assert(tonumber(s), "Enter a line number")), 0))
    end)
  elseif cmd == "files" or cmd == "outline" then
    local items = {}
    if cmd == "outline" then
      for _, t in ipairs(b.outline) do
        items[#items + 1] = {
          label = t.w .. "     /    " .. t.line,
          fn = function()
            self:focus(b, t.at)
          end,
        }
      end
    else
      for _, name in ipairs(p.names) do
        items[#items + 1] = {
          label = name,
          fn = function()
            self:focus(p.files[name])
          end,
        }
      end
    end
    self:choose(cmd == "files" and "Switch file" or "Symbols", items)
  elseif cmd == "format" then
    b:format()
  elseif cmd == "completion" then
    self:complete(false)
  elseif cmd == "imports" then
    p:imports()
  elseif cmd == "fix" then
    local items = {
      {
        label = "Reindent file",
        fn = function()
          b:format()
        end,
      },
      {
        label = "Organize module imports",
        fn = function()
          p:imports()
        end,
      },
    }
    local w = b:word()
    if p.files[w .. ".lua"] then
      table.insert(items, 1, {
        label = "Import " .. w,
        fn = function()
          p:import(w)
        end,
      })
    end
    if b.error then
      local missing = b.error:match("'([^']+)' expected")
      if missing and b.error:find("<eof>", 1, true) then
        table.insert(items, 1, {
          label = "Insert missing " .. missing,
          fn = function()
            b:seek(#b.text)
            b:input("\n" .. missing .. "\n")
          end,
        })
      end
      items[#items + 1] = {
        label = b.error,
        fn = function()
          self:focus(b, b:pos(b.issue, 0))
        end,
      }
    end
    self:choose("Code actions", items)
  elseif cmd == "extract" then
    ask("Extract selection as function   /   name(args)", function(n)
      p:extract(n)
    end)
  elseif cmd == "fold" then
    if b.lines[i].finish then
      b.fold[i] = not b.fold[i]
    end
  elseif cmd == "breakpoint" then
    b.bp[i] = not b.bp[i] and true or nil
  elseif cmd == "watch" then
    local items = {
      {
        label = "+ Add expression",
        fn = function()
          ask("Watch expression", function(s)
            table.insert(self.watches, s)
          end)
        end,
      },
    }
    for j, v in ipairs(self.watches) do
      items[#items + 1] = {
        label = "Remove   /   " .. v,
        fn = function()
          table.remove(self.watches, j)
        end,
      }
    end
    self:choose("Watches", items)
  elseif cmd == "clearcover" then
    p.coverage = nil
  elseif cmd == "run" or cmd == "debug" or cmd == "test" then
    self:run(cmd)
  elseif cmd == "build" or cmd == "install" then
    ask("Package version   /   " .. p.name, function(s)
      local base = p:build(s)
      self.note = "Built " .. base .. ".lua and " .. p.name .. ".obfix"
      if cmd == "install" then
        self:execute("fixpkg install " .. quote(base .. ".obfix"))
      end
    end, "1.0.0")
  elseif cmd == "terminal" then
    self:console("Terminal   /   " .. p.dir, self.busy and self.last or {}, true)
  elseif cmd == "output" then
    self:console("Output", self.last)
  elseif cmd == "stop" then
    if self.busy then
      self.pending = 82
    end
  elseif git[cmd] then
    p:save()
    exec(git[cmd])
  elseif cmd == "author" then
    ask("Author name", function(n)
      ask("Author email", function(e)
        exec("config user.name " .. quote(n) .. " && git config user.email " .. quote(e))
      end)
    end)
  elseif cmd == "commit" then
    ask("Commit staged changes", function(s)
      exec("commit -m " .. quote(s))
    end)
  elseif cmd == "origin" then
    ask("HTTPS origin URL", function(url)
      exec("remote add origin " .. remote(url))
    end)
  elseif cmd == "pull" then
    p:save()
    exec("pull --no-edit --no-rebase", function()
      self:open(p.name)
    end)
  elseif cmd == "clone" then
    assert(not p:dirty(), "Save your changes first")
    ask("Repository HTTPS URL", function(url)
      local repo = remote(url)
      ask("New folder in /Home", function(n)
        assert(P.valid(n), "Invalid folder name")
        self:execute("git clone --depth=1 --template= " .. repo .. " " .. quote(n), function()
          self:open(n)
        end, true)
      end)
    end)
  elseif cmd == "resolve" then
    local first, second, at = p:conflict()
    self:focus(b, at - 1)
    local items = {}
    for j, label in ipairs({ "Keep ours   /   " .. first, "Keep theirs   /   " .. second, "Keep both" }) do
      items[j] = {
        label = label:match("[^\n]+"),
        fn = function()
          p:conflict(j)
        end,
      }
    end
    self:choose("Resolve next conflict   /   " .. b.name, items)
  end
end
return A
