-- Neshoon entry point (presentations). Run: gui /Path/berlyxoffice/neshoon.lua
local src = debug.getinfo(1, 'S').source:sub(2)
local dir = src:match('^(.*)/[^/]*$') or '.'
package.path = dir .. '/?.lua;' .. dir .. '/common/?.lua;' .. dir .. '/formats/?.lua;' .. package.path
require('apps.neshoon').run()
