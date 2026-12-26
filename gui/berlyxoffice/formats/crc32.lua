-- crc32.lua - CRC-32 (IEEE 802.3, polynomial 0xEDB88320)
local bit = require('compat').bit
local M = {}
local T = {}
for i = 0, 255 do
  local c = i
  for _ = 1, 8 do
    if bit.band(c, 1) ~= 0 then c = bit.bxor(bit.rshift(c, 1), 0xEDB88320)
    else c = bit.rshift(c, 1) end
  end
  T[i] = c
end
function M.update(crc, s, i, j)
  crc = bit.bxor(crc or 0, 0xFFFFFFFF)
  for k = i or 1, j or #s do
    crc = bit.bxor(bit.rshift(crc, 8), T[bit.band(bit.bxor(crc, s:byte(k)), 0xFF)])
  end
  return bit.bxor(crc, 0xFFFFFFFF) % 4294967296
end
function M.compute(s) return M.update(0, s) end
-- Adler-32 for zlib streams.
function M.adler32(s)
  local a, b = 1, 0
  local i, n = 1, #s
  while i <= n do
    local j = math.min(n, i + 4095)
    for k = i, j do
      a = a + s:byte(k)
      b = b + a
    end
    a = a % 65521
    b = b % 65521
    i = j + 1
  end
  return b * 65536 + a
end
return M
