-- csv.lua - CSV (RFC 4180 style) reader/writer for Bechin.
local M = {}

function M.encode(rows)
  local out = {}
  for _, row in ipairs(rows) do
    local cells = {}
    for _, cell in ipairs(row) do
      local s = tostring(cell == nil and '' or cell)
      if s:find('[,"\r\n]') then s = '"' .. s:gsub('"', '""') .. '"' end
      cells[#cells + 1] = s
    end
    out[#out + 1] = table.concat(cells, ',')
  end
  return table.concat(out, '\n') .. '\n'
end

function M.decode(data)
  if type(data) ~= 'string' then return nil, 'CSV data must be text' end
  local rows = {}
  local row = {}
  local i, n = 1, #data
  local cell = {}
  local inq = false
  local function endcell()
    row[#row + 1] = table.concat(cell)
    cell = {}
  end
  local function endrow()
    endcell()
    rows[#rows + 1] = row
    row = {}
  end
  while i <= n do
    local c = data:sub(i, i)
    if inq then
      if c == '"' then
        if data:sub(i + 1, i + 1) == '"' then cell[#cell + 1] = '"'; i = i + 1
        else inq = false end
      else cell[#cell + 1] = c end
    else
      if c == '"' and #cell == 0 then inq = true
      elseif c == ',' then endcell()
      elseif c == '\r' then
        if data:sub(i + 1, i + 1) == '\n' then i = i + 1 end
        endrow()
      elseif c == '\n' then endrow()
      else cell[#cell + 1] = c end
    end
    i = i + 1
  end
  if #cell > 0 or #row > 0 then endrow() end
  -- drop a single trailing empty row created by a final newline
  if #rows > 0 then
    local last = rows[#rows]
    if #last == 1 and last[1] == '' then rows[#rows] = nil end
  end
  return {rows = rows}
end

return M
