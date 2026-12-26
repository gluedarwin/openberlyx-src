-- selftest.lua - run every BerlyxOffice headless self-test.
-- From the OpenBerlyx terminal:   gui /Path/berlyxoffice/selftest.lua
-- With a host LuaJIT/Lua 5.1+:    luajit selftest.lua
-- Prints PASS/FAIL lines and a summary; returns nothing (the OS shell has no
-- exit-code plumbing for gui scripts). No window is opened.
local src = debug.getinfo(1, 'S').source:sub(2)
local dir = src:match('^(.*)/[^/]*$') or '.'
package.path = dir .. '/?.lua;' .. dir .. '/common/?.lua;' .. dir .. '/formats/?.lua;' .. package.path

local run = require('tests.run')
local total = 0
for _, id in ipairs({'kesh', 'nevis', 'bechin', 'neshoon', 'khoon'}) do
  local fn = require('tests.' .. id .. '_test')
  total = total + run.run(id, fn)
end
if total == 0 then
  print('SELFTEST RESULT: ALL PASS')
else
  print(string.format('SELFTEST RESULT: %d FAILED', total))
end
