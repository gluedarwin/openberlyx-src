-- format.lua - capability reporting. Every exporter declares what it keeps
-- and what it drops; the UI shows this before saving.
local M = {}

function M.caps(list)
  -- list entries: {ext=, read='yes'|'partial'|'no', write=..., note=, drops={...}}
  return list
end

function M.describe(cap)
  local status = {yes = 'supported', partial = 'partial', no = 'not supported'}
  local lines = {}
  lines[#lines + 1] = string.format('%s   read: %s   write: %s', cap.ext,
    status[cap.read or 'no'] or cap.read, status[cap.write or 'no'] or cap.write)
  if cap.note then lines[#lines + 1] = '  ' .. cap.note end
  if cap.drops and #cap.drops > 0 then
    lines[#lines + 1] = '  Dropped on export: ' .. table.concat(cap.drops, ', ')
  end
  return table.concat(lines, '\n')
end

function M.find(caps, ext)
  for _, c in ipairs(caps) do
    if c.ext == ext then return c end
  end
end

function M.pre_save(caps, ext)
  -- Returns true when the export is allowed, plus a human-readable notice
  -- listing what will not be kept.
  local cap = M.find(caps, ext)
  if not cap or cap.write == 'no' then return false, 'Cannot save as .' .. tostring(ext) end
  if cap.drops and #cap.drops > 0 then
    return true, 'Saving .' .. ext .. ' will drop: ' .. table.concat(cap.drops, ', ')
  end
  return true, nil
end
return M
