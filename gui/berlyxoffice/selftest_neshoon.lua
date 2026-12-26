-- selftest_neshoon.lua - Neshoon headless self-test only.
local src = debug.getinfo(1, 'S').source:sub(2)
local dir = src:match('^(.*)/[^/]*$') or '.'
package.path = dir .. '/?.lua;' .. dir .. '/common/?.lua;' .. dir .. '/formats/?.lua;' .. package.path
local run = require('tests.run')
local total = run.run('neshoon', require('tests.neshoon_test'))
print(total == 0 and 'SELFTEST RESULT: ALL PASS' or ('SELFTEST RESULT: ' .. total .. ' FAILED'))
