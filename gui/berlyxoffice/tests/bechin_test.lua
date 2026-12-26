-- tests/bechin_test.lua - Bechin headless self-test.
return function(ok, eq)
  local bechin = require('apps.bechin')
  local csv = require('csv')
  local format = require('format')
  local xlsx = require('xlsx')

  local sheet = bechin.new_sheet()
  sheet.rows[2] = {'Paper', '12.5', '3', ''}
  sheet.rows[3] = {'Ink', '7', '2', ''}
  sheet.rows[4] = {'Tape', 'text', '4', ''}
  local sum, count = bechin.column_sum(sheet, 2)
  eq('sum column B', sum, 19.5)
  eq('numeric cell count', count, 2)
  local total, tcount = bechin.column_sum(sheet, 3)
  eq('sum column C', total, 9)
  eq('sum C skips header text', tcount, 3)

  -- CSV export/import
  local cdata, cerr = bechin.encode(sheet, 'csv')
  ok('csv encode', cdata ~= nil, cerr)
  local back, berr = bechin.decode(cdata, 'csv')
  ok('csv decode', back ~= nil, berr)
  eq('csv cell', back.rows[2][1], 'Paper')
  eq('csv numeric text kept', back.rows[2][2], '12.5')
  eq('csv row count', #back.rows, 12)

  local quoted = csv.decode('"a,b","say ""hi"""\n1,2\n')
  eq('csv quoted comma', quoted.rows[1][1], 'a,b')
  eq('csv doubled quote', quoted.rows[1][2], 'say "hi"')

  -- XLSX export/import
  local xdata, xerr = bechin.encode(sheet, 'xlsx')
  ok('xlsx encode', xdata ~= nil, xerr)
  local xback, xbErr = bechin.decode(xdata, 'xlsx')
  ok('xlsx decode', xback ~= nil, xbErr)
  eq('xlsx string cell', xback.rows[2][1], 'Paper')
  eq('xlsx number cell type', type(xback.rows[2][2]), 'number')
  eq('xlsx number value', xback.rows[2][2], 12.5)
  eq('xlsx third row', xback.rows[4][2], 'text')
  eq('xlsx sheet name', xback.name, 'Sheet1')

  -- xlsx reader on a foreign-style workbook (inline strings and numbers)
  local wb = xlsx.encode({name = 'Data', rows = {{'x', 1}, {true, 'y'}}})
  local wbd = xlsx.decode(wb)
  eq('inline string read', wbd.rows[1][1], 'x')
  eq('number read', wbd.rows[1][2], 1)

  -- Rejections and caps
  local bad = bechin.decode('not a workbook', 'xlsx')
  ok('bad xlsx rejected', bad == nil)
  local allow, notice = format.pre_save(bechin.caps, 'csv')
  ok('csv save warns about sheet name', allow and notice and notice:find('sheet name') ~= nil, notice)
  local allowx = format.pre_save(bechin.caps, 'xlsx')
  ok('xlsx save allowed', allowx == true)
end
