-- tests/run.lua - tiny headless test harness for the BerlyxOffice self-tests.
-- No UI, no display: each test calls only the app logic and format modules.
local M = {}

function M.run(app, fn)
  print('== ' .. app .. ' self-test ==')
  local pass, fail = 0, 0
  local function ok(name, cond, detail)
    if cond then
      pass = pass + 1
      print('  PASS  ' .. name)
    else
      fail = fail + 1
      print('  FAIL  ' .. name .. (detail and ('  [' .. tostring(detail) .. ']') or ''))
    end
  end
  local function eq(name, got, want)
    ok(name, got == want, 'got ' .. tostring(got) .. ', want ' .. tostring(want))
  end
  local ran, err = pcall(fn, ok, eq)
  if not ran then
    fail = fail + 1
    print('  ERROR ' .. tostring(err))
  end
  print(string.format('%s: %d passed, %d failed', app, pass, fail))
  return fail
end

return M
