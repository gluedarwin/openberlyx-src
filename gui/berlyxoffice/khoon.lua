-- Khoon entry point (audio workstation). Run: gui /Path/berlyxoffice/khoon.lua
local src = debug.getinfo(1, 'S').source:sub(2)
local dir = src:match('^(.*)/[^/]*$') or '.'
package.path = dir .. '/?.lua;' .. dir .. '/common/?.lua;' .. dir .. '/formats/?.lua;' .. package.path
require('apps.khoon').run()
