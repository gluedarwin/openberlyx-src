-- zip.lua - ZIP container reader/writer (store + deflate), pure LuaLuaJIT.
local compat = require('compat')
local crc32 = require('crc32')
local deflate = require('deflate')
local read_u16le, read_u32le, u16le, u32le = compat.read_u16le, compat.read_u32le, compat.u16le, compat.u32le
local floor = math.floor
local M = {}

local function find_eocd(data)
  local n = #data
  for i = n - 21, math.max(1, n - 65557), -1 do
    if data:sub(i, i + 3) == 'PK\5\6' then return i end
  end
  return nil
end

-- Parse a ZIP archive. Returns {order={names}, files={[name]={data=...,method=...,crc=...}}}
function M.parse(data)
  if type(data) ~= 'string' then return nil, 'ZIP data must be a string' end
  local eocd = find_eocd(data)
  if not eocd then return nil, 'not a ZIP archive (missing end of central directory)' end
  local entries = read_u16le(data, eocd + 10)
  local cd_size = read_u32le(data, eocd + 12)
  local cd_off = read_u32le(data, eocd + 16)
  if cd_off == 0xFFFFFFFF or entries == 0xFFFF then return nil, 'ZIP64 archives are not supported' end
  if cd_off + cd_size > #data + 1 then return nil, 'ZIP central directory is out of range' end
  local result = {order = {}, files = {}}
  local p = cd_off + 1
  for i = 1, entries do
    if data:sub(p, p + 3) ~= 'PK\1\2' then return nil, 'bad ZIP central directory entry' end
    local flags = read_u16le(data, p + 8)
    local method = read_u16le(data, p + 10)
    local crc = read_u32le(data, p + 16)
    local csize = read_u32le(data, p + 20)
    local usize = read_u32le(data, p + 24)
    local nlen = read_u16le(data, p + 28)
    local elen = read_u16le(data, p + 30)
    local clen = read_u16le(data, p + 32)
    local loff = read_u32le(data, p + 42)
    local name = data:sub(p + 46, p + 46 + nlen - 1)
    if compat.bit.band(flags, 1) ~= 0 and name:find('\0') then return nil, 'encrypted ZIP entries are not supported' end
    if data:sub(loff + 1, loff + 4) ~= 'PK\3\4' then return nil, 'bad ZIP local header for ' .. name end
    local lnlen = read_u16le(data, loff + 27)
    local lelen = read_u16le(data, loff + 29)
    local start = loff + 30 + lnlen + lelen + 1
    local cdata = data:sub(start, start + csize - 1)
    if #cdata < csize then return nil, 'truncated ZIP entry data for ' .. name end
    local content
    if method == 0 then content = cdata
    elseif method == 8 then
      content, cdata_err = deflate.inflate_raw(cdata)
      if not content then return nil, 'cannot inflate ' .. name .. ': ' .. tostring(cdata_err) end
    else
      return nil, 'unsupported ZIP compression method ' .. method .. ' for ' .. name
    end
    if #content ~= usize then return nil, 'ZIP size mismatch for ' .. name end
    local actual_crc = crc32.compute(content)
    if actual_crc ~= crc then return nil, 'ZIP CRC mismatch for ' .. name end
    result.order[#result.order + 1] = name
    result.files[name] = {data = content, method = method, crc = crc}
    p = p + 46 + nlen + elen + clen
  end
  return result
end

-- entries: array of {name=string, data=string, store=boolean}
function M.build(entries)
  local out, central = {}, {}
  local offset = 0
  -- Fixed DOS timestamp: 2026-01-01 00:00:00
  local dostime, dosdate = 0, ((2026 - 1980) * 512) + (1 * 32) + 1
  for _, e in ipairs(entries) do
    local name, data = e.name, e.data or ''
    -- UTF-8 flag when the name has high bytes
    local flags = 0
    for i = 1, #name do if name:byte(i) > 127 then flags = 0x0800 break end end
    local method = e.store and 0 or 8
    local payload = data
    if method == 8 then
      payload = deflate.deflate_raw(data)
      if #payload >= #data then method, payload = 0, data end
    end
    local crc = crc32.compute(data)
    local lh = 'PK\3\4' .. u16le(20) .. u16le(flags) .. u16le(method) .. u16le(dostime) .. u16le(dosdate)
      .. u32le(crc) .. u32le(#payload) .. u32le(#data) .. u16le(#name) .. u16le(0)
      .. name
    out[#out + 1] = lh .. payload
    central[#central + 1] = 'PK\1\2' .. u16le(20) .. u16le(20) .. u16le(flags) .. u16le(method)
      .. u16le(dostime) .. u16le(dosdate) .. u32le(crc) .. u32le(#payload) .. u32le(#data)
      .. u16le(#name) .. u16le(0) .. u16le(0) .. u16le(0) .. u16le(0) .. u32le(0) .. u32le(offset) .. name
    offset = offset + #lh + #payload
  end
  local cd = table.concat(central)
  local eocd = 'PK\5\6' .. u16le(0) .. u16le(0) .. u16le(#entries) .. u16le(#entries)
    .. u32le(#cd) .. u32le(offset) .. u16le(0)
  return table.concat(out) .. cd .. eocd
end
return M
