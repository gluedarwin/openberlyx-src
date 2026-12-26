-- wav.lua - RIFF/WAVE PCM reader and writer (16-bit PCM, mono/stereo).
-- OpenBerlyx has no Lua audio device (see PLATFORM GAPS); this module reads
-- and writes files offline for Khoon.
local C = require('compat')
local u16le, u32le, read_u16le, read_u32le = C.u16le, C.u32le, C.read_u16le, C.read_u32le
local M = {}

-- samples: array of numbers in -1..1 (or integer 16-bit if opts.int16).
-- opts: {rate=44100, channels=1, bits=16}
function M.encode(samples, opts)
  opts = opts or {}
  local rate = opts.rate or 44100
  local channels = opts.channels or 1
  local bits = opts.bits or 16
  if bits ~= 16 and bits ~= 8 then return nil, 'Only 8-bit or 16-bit PCM WAV is supported' end
  local bytes = {}
  local frame = channels
  local function push(v)
    if bits == 16 then
      if v < 0 then v = 0 elseif v > 1 then v = 1 end
      local s = math.floor(v * 32767 + 0.5)
      if s > 32767 then s = 32767 elseif s < -32768 then s = -32768 end
      if s < 0 then s = s + 65536 end
      bytes[#bytes + 1] = string.char(s % 256, math.floor(s / 256) % 256)
    else
      if v < -1 then v = -1 elseif v > 1 then v = 1 end
      bytes[#bytes + 1] = string.char(math.floor((v + 1) * 127.5 + 0.5) % 256)
    end
  end
  for i = 1, #samples do
    local s = samples[i]
    if type(s) == 'table' then
      for ch = 1, frame do push(s[ch] or 0) end
    else
      for _ = 1, frame do push(s) end
    end
  end
  local data = table.concat(bytes)
  local block_align = channels * (bits / 8)
  local fmt = u16le(1) .. u16le(channels) .. u32le(rate) .. u32le(rate * block_align)
    .. u16le(block_align) .. u16le(bits)
  local out = 'RIFF' .. u32le(4 + (8 + #fmt) + (8 + #data)) .. 'WAVE'
    .. 'fmt ' .. u32le(#fmt) .. fmt .. 'data' .. u32le(#data) .. data
  return out
end

-- Decode a PCM WAV. Returns {samples = {mono floats -1..1}, rate, channels, bits, count}
function M.decode(data)
  if type(data) ~= 'string' or #data < 12 or data:sub(1, 4) ~= 'RIFF' or data:sub(9, 12) ~= 'WAVE' then
    return nil, 'Not a WAV file'
  end
  local pos = 13
  local fmt, pcm
  while pos + 7 <= #data do
    local id = data:sub(pos, pos + 3)
    local len = read_u32le(data, pos + 4)
    local body = pos + 8
    if id == 'fmt ' then
      local tag = read_u16le(data, body)
      local ch = read_u16le(data, body + 2)
      local rate = read_u32le(data, body + 4)
      local bits = read_u16le(data, body + 14)
      fmt = {tag = tag, channels = ch, rate = rate, bits = bits}
    elseif id == 'data' then
      pcm = data:sub(body, body + len - 1)
      break
    end
    pos = body + len + (len % 2)
  end
  if not fmt then return nil, 'WAV file has no fmt chunk' end
  if fmt.tag ~= 1 then return nil, 'Only PCM WAV is supported (format tag ' .. fmt.tag .. ')' end
  if fmt.bits ~= 16 and fmt.bits ~= 8 then return nil, 'Only 8-bit and 16-bit WAV are supported' end
  if not pcm then return nil, 'WAV file has no data chunk' end
  local ch = math.max(1, fmt.channels)
  local width = fmt.bits / 8
  local samples = {}
  local frames = math.floor(#pcm / (width * ch))
  for i = 0, frames - 1 do
    local sum = 0
    for c = 0, ch - 1 do
      local o = (i * ch + c) * width + 1
      if fmt.bits == 16 then
        local lo, hi = pcm:byte(o, o + 1)
        local v = lo + hi * 256
        if v >= 32768 then v = v - 65536 end
        sum = sum + v / 32768
      else
        sum = sum + (pcm:byte(o) - 128) / 128
      end
    end
    samples[#samples + 1] = sum / ch
  end
  return {samples = samples, rate = fmt.rate, channels = ch, bits = fmt.bits, count = frames}
end

function M.is_wav(s) return type(s) == 'string' and #s >= 12 and s:sub(1, 4) == 'RIFF' and s:sub(9, 12) == 'WAVE' end
return M
