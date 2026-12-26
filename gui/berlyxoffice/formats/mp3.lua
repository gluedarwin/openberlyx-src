-- mp3.lua - MP3 container inspector (ID3 tags + MPEG audio frame headers).
-- HONEST LIMIT: BerlyxOffice does not implement MP3 encoding or MP3->PCM
-- decoding. The format layer never writes an invalid MP3: any attempt to
-- encode or decode samples returns an error with a clear message, and the
-- UI shows the same message in a dialog. What is supported: reading file
-- information (duration, bitrate, sample rate, channels, tag text) and
-- *copying* an existing MP3 file unchanged into a project.
local C = require('compat')
local M = {}
M.ENCODE_ERROR = 'MP3 encoding is not supported by BerlyxOffice. Choose WAV for a written audio file.'
M.DECODE_ERROR = 'MP3 decoding to audio samples is not supported by BerlyxOffice. Use a WAV file to edit or play audio.'

local BITRATES = {
  -- [version] = { [layer] = { ... } }  version 1 = MPEG1, 2 = MPEG2/2.5
  [1] = {
    [1] = {0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448},
    [2] = {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384},
    [3] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},
  },
  [2] = {
    [1] = {0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256},
    [2] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
    [3] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160},
  },
}
local RATES = {
  [1] = {44100, 48000, 32000},
  [2] = {22050, 24000, 16000},
  [3] = {11025, 12000, 8000},
}

local function parse_frame_header(b0, b1, b2, b3)
  if b0 ~= 0xFF or C.bit.band(b1, 0xE0) ~= 0xE0 then return nil end
  local verbit = C.bit.band(C.bit.rshift(b1, 3), 3)
  local layerbit = C.bit.band(C.bit.rshift(b1, 1), 3)
  if verbit == 1 or layerbit == 0 then return nil end
  local version = (verbit == 3) and 1 or ((verbit == 2) and 2 or 3)
  local layer = 4 - layerbit -- 1, 2 or 3
  local br_idx = C.bit.rshift(b2, 4)
  local sr_idx = C.bit.band(C.bit.rshift(b2, 2), 3)
  if br_idx == 0 or br_idx == 15 or sr_idx == 3 then return nil end
  local brtab = BITRATES[version == 1 and 1 or 2][layer]
  local bitrate = brtab and brtab[br_idx + 1] or 0
  local rate = RATES[version][sr_idx + 1]
  local pad = C.bit.band(C.bit.rshift(b2, 1), 1)
  local mode = C.bit.rshift(b3, 6)
  local channels = (mode == 3) and 1 or 2
  local samples, size
  if layer == 1 then
    samples = 384
    size = math.floor((12 * bitrate * 1000 / rate) + pad) * 4
  elseif layer == 2 then
    samples = 1152
    size = math.floor(144 * bitrate * 1000 / rate) + pad
  else
    samples = (version == 1) and 1152 or 576
    size = math.floor((version == 1 and 144 or 72) * bitrate * 1000 / rate) + pad
  end
  return {version = version, layer = layer, bitrate = bitrate, rate = rate,
    channels = channels, samples = samples, size = size, padding = pad, mode = mode}
end

local function read_id3v2(data)
  if data:sub(1, 3) ~= 'ID3' then return 0, nil end
  local ver = data:byte(4)
  local flags = data:byte(6)
  local size = 0
  for i = 7, 10 do size = size * 128 + (data:byte(i) % 128) end
  local tags = {version = ver}
  local body = data:sub(11, 10 + size)
  if flags and C.bit.band(flags, 0x40) ~= 0 then -- extended header
    -- skip extended header size (synchsafe 4 bytes)
  end
  local function frame(idlen)
    local p = 1
    while p + 10 <= #body do
      local id = body:sub(p, p + 3)
      if not id:match('^[A-Z0-9]+$') then break end
      local fsize = 0
      for i = 1, 4 do fsize = fsize * 128 + (body:byte(p + 3 + i) % 128) end
      if fsize <= 0 or p + 10 + fsize - 1 > #body then break end
      local txt = body:sub(p + 10, p + 10 + fsize - 1)
      local enc = txt:byte(1)
      local s = txt:sub(2)
      if enc == 0 then s = s:gsub('%z.*', '')
      elseif enc == 3 then s = s:gsub('%z.*', '')
      elseif enc == 1 or enc == 2 then
        -- UTF-16: keep the low byte of ASCII code units
        local out = {}
        for i = 2, #s, 2 do
          local lo, hi = s:byte(i, i + 1)
          if lo == 0 and hi == 0 then break end
          if hi == 0 and lo and lo < 128 then out[#out + 1] = string.char(lo) end
        end
        s = table.concat(out)
      end
      tags[#tags + 1] = {id = id, text = s}
      tags[id] = s
      p = p + 10 + fsize
    end
  end
  frame()
  return size + 10, tags
end

-- Inspect an MP3 file. Returns info table or nil, err.
function M.inspect(data)
  if type(data) ~= 'string' or #data < 4 then return nil, 'Not an MP3 file' end
  local start, tags = read_id3v2(data)
  -- Find the first valid frame header at or after the tag.
  local pos = start + 1
  local limit = math.min(#data - 3, start + 8192)
  local hdr, hpos
  while pos <= limit do
    hdr = parse_frame_header(data:byte(pos), data:byte(pos + 1), data:byte(pos + 2), data:byte(pos + 3))
    if hdr then hpos = pos; break end
    pos = pos + 1
  end
  if not hdr then
    if data:sub(start + 1, start + 3):match('^TAG') then
      return {valid = true, has_tag = true, frames = 0, duration = 0, note = 'ID3 tag only'}
    end
    return nil, 'No MPEG audio frame found (not an MP3 file)'
  end
  -- Walk frames to count them and find the audio length.
  local frames, total_samples = 0, 0
  local p = hpos
  local last_end = #data
  -- ID3v1 tag = last 128 bytes starting with "TAG"
  if #data >= 128 and data:sub(#data - 127, #data - 125) == 'TAG' then last_end = #data - 128 end
  local bitrates = {}
  while p + 3 <= last_end do
    local h = parse_frame_header(data:byte(p), data:byte(p + 1), data:byte(p + 2), data:byte(p + 3))
    if not h or h.size <= 0 then break end
    frames = frames + 1
    total_samples = total_samples + h.samples
    bitrates[#bitrates + 1] = h.bitrate
    p = p + h.size
  end
  if frames == 0 then return nil, 'MPEG frame header found but no complete frames' end
  local duration = total_samples / hdr.rate
  local avg = duration > 0 and (total_samples * 0) or 0
  -- Estimate average bitrate from file bytes and duration.
  local avg_bitrate = duration > 0 and ((last_end - hpos + 1) * 8 / duration / 1000) or hdr.bitrate
  return {
    valid = true, frames = frames, duration = duration, rate = hdr.rate,
    bitrate = hdr.bitrate, avg_bitrate = avg_bitrate, channels = hdr.channels,
    layer = hdr.layer, version = hdr.version, samples = total_samples,
    tags = tags, tag_text = tags and (tags.TIT2 or tags.TT2) or nil,
    artist = tags and (tags.TPE1 or tags.TP1) or nil,
  }
end

-- Refusals. Both return nil, message -- never produce an invalid MP3.
function M.encode(samples, opts)
  return nil, M.ENCODE_ERROR
end
function M.decode(data)
  return nil, M.DECODE_ERROR
end
function M.is_mp3(data)
  if type(data) ~= 'string' then return false end
  if data:sub(1, 3) == 'ID3' then return true end
  return parse_frame_header(data:byte(1), data:byte(2), data:byte(3), data:byte(4)) ~= nil
end
return M
