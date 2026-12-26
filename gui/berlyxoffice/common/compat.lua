-- compat.lua - Lua 5.1 / LuaJIT compatibility helpers.
-- Uses the native LuaJIT `bit` library when present, otherwise a pure-Lua
-- fallback so the format layer can be self-tested with any Lua 5.1+ runtime.
local M = {}
local ok, native = pcall(require, 'bit')
if ok then
  M.bit = native
else
  local MOD = 4294967296.0
  local function norm(x)
    x = x % MOD
    if x < 0 then x = x + MOD end
    return x
  end
  local bandT, borT, bxorT = {}, {}, {}
  for a = 0, 255 do
    for b = 0, 255 do
      local andv, orv, xorv = 0, 0, 0
      local p = 1
      local aa, bb = a, b
      for _ = 1, 8 do
        local x, y = aa % 2, bb % 2
        if x == 1 and y == 1 then andv = andv + p end
        if x == 1 or y == 1 then orv = orv + p end
        if x ~= y then xorv = xorv + p end
        aa, bb, p = (aa - x) / 2, (bb - y) / 2, p * 2
      end
      local k = a * 256 + b
      bandT[k], borT[k], bxorT[k] = andv, orv, xorv
    end
  end
  local function bytes(x)
    x = norm(x)
    local t = {}
    for i = 1, 4 do
      local v = x % 256
      t[i] = v
      x = (x - v) / 256
    end
    return t
  end
  local function join(t)
    return ((t[4] * 256 + t[3]) * 256 + t[2]) * 256 + t[1]
  end
  local function fold(tab, a, b)
    a, b = norm(a), norm(b)
    local x, y = bytes(a), bytes(b)
    return join({tab[x[1] * 256 + y[1]], tab[x[2] * 256 + y[2]],
                 tab[x[3] * 256 + y[3]], tab[x[4] * 256 + y[4]]})
  end
  local bitlib = {}
  function bitlib.band(a, b) return fold(bandT, a, b) end
  function bitlib.bor(a, b) return fold(borT, a, b) end
  function bitlib.bxor(a, b) return fold(bxorT, a, b) end
  function bitlib.bnot(a) return 4294967295 - norm(a) end
  function bitlib.lshift(a, n)
    n = n % 32
    if n == 0 then return norm(a) end
    return norm(norm(a) * 2 ^ n)
  end
  function bitlib.rshift(a, n)
    n = n % 32
    return math.floor(norm(a) / 2 ^ n)
  end
  function bitlib.arshift(a, n)
    a = norm(a)
    if a >= 2147483648 then a = a - MOD end
    n = n % 32
    return math.floor(a / 2 ^ n) % MOD
  end
  function bitlib.rol(a, n)
    n = n % 32
    if n == 0 then return norm(a) end
    return norm(norm(a) * 2 ^ n + math.floor(norm(a) / 2 ^ (32 - n)))
  end
  function bitlib.ror(a, n) return bitlib.rol(a, 32 - (n % 32)) end
  function bitlib.tobit(a) return (norm(a) >= 2147483648) and (norm(a) - MOD) or norm(a) end
  M.bit = bitlib
end
M.unpack = table.unpack or unpack
M.format = string.format
function M.hex2bytes(s)
  s = s:gsub('%s', '')
  return (s:gsub('..', function(h) return string.char(tonumber(h, 16)) end))
end
function M.bytes2hex(s)
  return (s:gsub('.', function(c) return string.format('%02X', c:byte()) end))
end
-- IEEE-754 double <-> integer bytes (little endian) used by WAV/PDF helpers.
function M.u16le(n) return string.char(n % 256, math.floor(n / 256) % 256) end
function M.u32le(n)
  return string.char(n % 256, math.floor(n / 256) % 256,
    math.floor(n / 65536) % 256, math.floor(n / 16777216) % 256)
end
local function u16be_body(n)
  return string.char(math.floor(n / 256) % 256, n % 256)
end
M.u16be_body = u16be_body
function M.u32be(n)
  return string.char(math.floor(n / 16777216) % 256, math.floor(n / 65536) % 256,
    math.floor(n / 256) % 256, n % 256)
end
function M.read_u16le(s, i)
  local a, b = s:byte(i, i + 1)
  return a + b * 256
end
function M.read_u32le(s, i)
  local a, b, c, d = s:byte(i, i + 3)
  return a + b * 256 + c * 65536 + d * 16777216
end
function M.read_u32be(s, i)
  local a, b, c, d = s:byte(i, i + 3)
  return ((a * 256 + b) * 256 + c) * 256 + d
end
-- Signed 32-bit sample of a Lua number.
function M.s32(n)
  n = math.floor(n) % 4294967296
  return n
end
-- UTF-8 iteration helper.
function M.utf8chars(s)
  local out, i, n = {}, 1, #s
  while i <= n do
    local c = s:byte(i)
    local len = 1
    if c >= 240 then len = 4 elseif c >= 224 then len = 3 elseif c >= 192 then len = 2 end
    out[#out + 1] = s:sub(i, i + len - 1)
    i = i + len
  end
  return out
end
M.utf8len = function(s)
  local n = 0
  for _ in s:gmatch('[%z\1-\127\194-\244][\128-\191]*') do n = n + 1 end
  return n
end
-- Base64 (used by SVG embedded images and e-mail-friendly payloads).
local B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'
function M.b64encode(s)
  local out = {}
  for i = 1, #s, 3 do
    local a, b, c = s:byte(i, i + 2)
    local n = (a or 0) * 65536 + (b or 0) * 256 + (c or 0)
    local x1 = math.floor(n / 262144) % 64
    local x2 = math.floor(n / 4096) % 64
    local x3 = math.floor(n / 64) % 64
    local x4 = n % 64
    out[#out + 1] = B64:sub(x1 + 1, x1 + 1) .. B64:sub(x2 + 1, x2 + 1)
      .. (b and B64:sub(x3 + 1, x3 + 1) or '=') .. (c and B64:sub(x4 + 1, x4 + 1) or '=')
  end
  return table.concat(out)
end
function M.b64decode(s)
  s = s:gsub('[^%w%+/=]', '')
  local out = {}
  for i = 1, #s, 4 do
    local c1, c2, c3, c4 = s:sub(i, i), s:sub(i + 1, i + 1), s:sub(i + 2, i + 2), s:sub(i + 3, i + 3)
    local function v(ch) if not ch or ch == '=' then return 0 end return (B64:find(ch, 1, true) or 1) - 1 end
    local n = v(c1) * 262144 + v(c2) * 4096 + v(c3) * 64 + v(c4)
    local a, b, c = math.floor(n / 65536) % 256, math.floor(n / 256) % 256, n % 256
    out[#out + 1] = string.char(a) .. (c3 ~= '=' and string.char(b) or '') .. (c4 ~= '=' and string.char(c) or '')
  end
  return table.concat(out)
end
-- HTML/XML escaping.
function M.escape(s)
  return (s:gsub('&', '&amp;'):gsub('<', '&lt;'):gsub('>', '&gt;'):gsub('"', '&quot;'))
end
return M
