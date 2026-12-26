-- launch.lua - BerlyxOffice hub window: hosts all five apps in one process.
-- Run from OpenBerlyx Terminal with:  gui /Path/To/berlyxoffice/launch.lua
local src = debug.getinfo(1, 'S').source:sub(2)
local dir = src:match('^(.*)/[^/]*$') or '.'
package.path = dir .. '/?.lua;' .. dir .. '/common/?.lua;' .. dir .. '/formats/?.lua;' .. package.path

if type(ui) ~= 'table' then
  io.stderr:write('BerlyxOffice needs the OpenBerlyx GUI host: gui ' .. dir .. '/launch.lua\n')
  os.exit(1)
end

local apps = {
  {id = 'nevis', name = 'Nevis', mod = require('apps.nevis')},
  {id = 'bechin', name = 'Bechin', mod = require('apps.bechin')},
  {id = 'neshoon', name = 'Neshoon', mod = require('apps.neshoon')},
  {id = 'khoon', name = 'Khoon', mod = require('apps.khoon')},
  {id = 'kesh', name = 'Kesh', mod = require('apps.kesh')},
}

local current = nil
local content = ui.column{grow = 1}
local host = {open = nil}
local header = ui.row{height = 40, gap = 6, ui.label{text = 'BerlyxOffice', style = ui.title, grow = 1}}

local function show(id)
  for _, b in ipairs(header) do
    if b.appid then b.primary = b.appid == id end
  end
  if current then content:remove(current) end
  for _, a in ipairs(apps) do
    if a.id == id then a.view = a.view or a.mod.build(host); current = a.view end
  end
  if current then content:add(current) end
  ui.invalidate()
end
host.open = show

for _, a in ipairs(apps) do
  local b = ui.button{text = a.name, width = 86, height = 40, radius = 10}
  b.appid = a.id
  b:on('clicked', function() show(a.id) end)
  header[#header + 1] = b
end

local root = ui.column{pad = 10, gap = 6, header, content}
show('nevis')
ui.run(root)
