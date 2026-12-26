-- mp4.lua - MP4 (ISO BMFF) writer/reader with Photo-JPEG (MJPEG) video.
-- HONEST LIMIT: this is NOT H.264/AVC. Each video frame is a baseline JPEG
-- sample stored in a 'mjpg' track; the movie asks for the 'mjpg' codec so a
-- player either plays it or says the codec is unknown. No audio track.
local C = require('compat')
local u32be, u16be, read_u32be = C.u32be, C.u16be_body, C.read_u32be
local M = {}
M.CODEC_NOTE = 'MP4 uses Photo-JPEG (MJPEG) frames, not H.264. Many players accept it; some do not.'

local function box(kind, ...)
  local parts = {...}
  return u32be(8 + #table.concat(parts)) .. kind .. table.concat(parts)
end
local function fullbox(kind, version, flags, ...)
  local parts = {...}
  local vf = string.char(version, math.floor(flags / 65536) % 256, math.floor(flags / 256) % 256, flags % 256)
  return u32be(12 + #table.concat(parts)) .. kind .. vf .. table.concat(parts)
end
local UNITY = u32be(0x00010000) .. u32be(0) .. u32be(0) .. u32be(0) .. u32be(0x00010000)
  .. u32be(0) .. u32be(0) .. u32be(0) .. u32be(0x40000000)

-- frames: list of JPEG strings; opts: {fps=24, width=, height=}
function M.encode(frames, opts)
  opts = opts or {}
  if type(frames) ~= 'table' or #frames == 0 then return nil, 'MP4 needs at least one frame' end
  local fps = opts.fps or 24
  local w, h = opts.width or 0, opts.height or 0
  if w < 1 or h < 1 then
    -- Read from first JPEG SOF
    local j = frames[1]
    local p = 3
    while p < #j do
      if j:byte(p) == 0xFF and (j:byte(p + 1) == 0xC0 or j:byte(p + 1) == 0xC1 or j:byte(p + 1) == 0xC2) then
        h = j:byte(p + 5) * 256 + j:byte(p + 6)
        w = j:byte(p + 7) * 256 + j:byte(p + 8)
        break
      elseif j:byte(p) == 0xFF then
        local len = j:byte(p + 2) * 256 + j:byte(p + 3)
        if not len or len < 2 then break end
        p = p + 2 + len
      else p = p + 1 end
    end
  end
  if w < 1 or h < 1 then return nil, 'Cannot read the frame size from the JPEG' end
  local n = #frames
  local ftyp = box('ftyp', 'isom', u32be(512), 'isom', 'mp42', 'mjpg')
  local mdat_raw = table.concat(frames)
  local mdat = u32be(8 + #mdat_raw) .. 'mdat' .. mdat_raw
  local data_offset = #ftyp + 9 -- first sample byte inside mdat (1-based)
  local mvhd = fullbox('mvhd', 0, 0, u32be(0), u32be(0), u32be(fps), u32be(n),
    u32be(0x00010000), u16be(0x0100), u16be(0), u32be(0), u32be(0), UNITY,
    u32be(0), u32be(0), u32be(0), u32be(0), u32be(0), u32be(0), u32be(2))
  local tkhd = fullbox('tkhd', 0, 7, u32be(0), u32be(0), u32be(1), u32be(0), u32be(n),
    u32be(0), u32be(0), u16be(0), u16be(0), u16be(0), u16be(0), UNITY,
    u32be(w * 65536), u32be(h * 65536))
  local mdhd = fullbox('mdhd', 0, 0, u32be(0), u32be(0), u32be(fps), u32be(n), u16be(0x55C4), u16be(0))
  local name = 'VideoHandler\0'
  local hdlr = fullbox('hdlr', 0, 0, u32be(0), 'vide', u32be(0), u32be(0), u32be(0), name)
  local vmhd = fullbox('vmhd', 0, 1, u16be(0), u16be(0), u16be(0), u16be(0))
  local dref = fullbox('dref', 0, 0, u32be(1), fullbox('url ', 0, 1))
  local dinf = box('dinf', dref)
  local cname = 'Photo - JPEG'
  local cname32 = string.char(#cname) .. cname .. string.rep('\0', 31 - #cname)
  local mjpg = box('mjpg', string.rep('\0', 6), u16be(1), u16be(0), u16be(0), u32be(0), u32be(0), u32be(0),
    u16be(w), u16be(h), u32be(0x00480000), u32be(0x00480000), u32be(0), u16be(1), cname32, u16be(0x0018), u16be(0xFFFF))
  local stsd = fullbox('stsd', 0, 0, u32be(1), mjpg)
  local stts = fullbox('stts', 0, 0, u32be(1), u32be(n), u32be(1))
  local stsc = fullbox('stsc', 0, 0, u32be(1), u32be(1), u32be(n), u32be(1))
  local sizes = {u32be(0), u32be(n)}
  for i = 1, n do sizes[#sizes + 1] = u32be(#frames[i]) end
  local stsz = fullbox('stsz', 0, 0, table.concat(sizes))
  local stco = fullbox('stco', 0, 0, u32be(1), u32be(data_offset))
  local stbl = box('stbl', stsd, stts, stsc, stsz, stco)
  local minf = box('minf', vmhd, dinf, stbl)
  local mdia = box('mdia', mdhd, hdlr, minf)
  local trak = box('trak', tkhd, mdia)
  local moov = box('moov', mvhd, trak)
  return ftyp .. mdat .. moov
end

local function iter_boxes(data, startpos, endpos)
  local out = {}
  local p = startpos
  while p + 7 <= endpos do
    local size = read_u32be(data, p)
    local kind = data:sub(p + 4, p + 7)
    local hdr = 8
    if size == 1 then
      -- 64-bit size
      local hi, lo = read_u32be(data, p + 8), read_u32be(data, p + 12)
      size = hi * 4294967296 + lo
      hdr = 16
    elseif size == 0 then size = endpos - p + 1 end
    if size < hdr or p + size - 1 > endpos then break end
    out[#out + 1] = {kind = kind, pos = p, size = size, hdr = hdr}
    p = p + size
  end
  return out
end

local function find_box(data, startpos, endpos, kind)
  for _, b in ipairs(iter_boxes(data, startpos, endpos)) do
    if b.kind == kind then return b end
  end
end

function M.is_mp4(data)
  if type(data) ~= 'string' or #data < 12 then return false end
  local k = data:sub(5, 8)
  return k == 'ftyp' or k == 'moov' or k == 'mdat' or k == 'free' or k == 'wide'
end

-- Returns {width, height, fps, frames={jpeg strings}, codec=}
function M.decode(data)
  if not M.is_mp4(data) then return nil, 'Not an MP4 file' end
  local top = iter_boxes(data, 1, #data)
  local moov
  for _, b in ipairs(top) do
    if b.kind == 'moov' then moov = b end
  end
  if not moov then return nil, 'MP4 file has no moov box' end
  local info = {frames = {}, fps = 24, timescale = 24}
  local function walk_stbl(stbl_start, stbl_end)
    local stsd = find_box(data, stbl_start, stbl_end, 'stsd')
    if stsd then
      local p = stsd.pos + stsd.hdr + 8
      local entry = data:sub(p + 4, p + 7)
      info.codec = entry
      local w = data:byte(p + 8 + 24) * 256 + data:byte(p + 8 + 25)
      local h = data:byte(p + 8 + 26) * 256 + data:byte(p + 8 + 27)
      info.width, info.height = w, h
    end
    local stts = find_box(data, stbl_start, stbl_end, 'stts')
    if stts then
      local p = stts.pos + stts.hdr + 4
      local count = read_u32be(data, p + 4)
      local delta = read_u32be(data, p + 8)
      if delta and delta > 0 then info.fps = math.floor(info.timescale / delta + 0.5) end
    end
    local stsz = find_box(data, stbl_start, stbl_end, 'stsz')
    local stco = find_box(data, stbl_start, stbl_end, 'stco')
    local stsc = find_box(data, stbl_start, stbl_end, 'stsc')
    if stsz and stco then
      local p = stsz.pos + stsz.hdr + 4
      local fixed = read_u32be(data, p)
      local count = read_u32be(data, p + 4)
      local sizes = {}
      if fixed ~= 0 then
        for i = 1, count do sizes[i] = fixed end
      else
        for i = 1, count do sizes[i] = read_u32be(data, p + 8 + (i - 1) * 4) end
      end
      -- chunk offsets
      local cp = stco.pos + stco.hdr + 4
      local nchunks = read_u32be(data, cp)
      local offsets = {}
      for i = 1, math.min(nchunks, 100000) do offsets[i] = read_u32be(data, cp + 4 + (i - 1) * 4) end
      -- sample-to-chunk table -> map each sample to a file offset
      local spc = {}
      if stsc then
        local q = stsc.pos + stsc.hdr + 4
        local n = read_u32be(data, q)
        for i = 1, math.min(n, 10000) do
          local first = read_u32be(data, q + 4 + (i - 1) * 12)
          local per = read_u32be(data, q + 8 + (i - 1) * 12)
          spc[#spc + 1] = {first = first, per = per}
        end
      end
      local sample_offsets = {}
      if #spc > 0 then
        local si = 1
        local function per_for(chunk)
          local per = spc[1].per
          for i = 1, #spc do if chunk >= spc[i].first then per = spc[i].per end end
          return per
        end
        for c = 1, nchunks do
          local off = offsets[c]
          local per = per_for(c)
          for k = 0, per - 1 do
            if si > count then break end
            sample_offsets[si] = off
            off = off + (sizes[si] or 0)
            si = si + 1
          end
        end
      end
      info.sample_count = count
      for i = 1, count do
        local off = sample_offsets[i]
        local sz = sizes[i]
        if off and sz and off + sz - 1 <= #data then
          info.frames[#info.frames + 1] = data:sub(off, off + sz - 1)
        end
      end
    end
  end
  local function find_trak(start, endp)
    for _, b in ipairs(iter_boxes(data, start, endp)) do
      if b.kind == 'trak' then
        local mdia = find_box(data, b.pos + b.hdr, b.pos + b.size - 1, 'mdia')
        if mdia then
          local hdlr = find_box(data, mdia.pos + mdia.hdr, mdia.pos + mdia.size - 1, 'hdlr')
          local is_video = hdlr and data:sub(hdlr.pos + hdlr.hdr + 8, hdlr.pos + hdlr.hdr + 11) == 'vide'
          local mdhd = find_box(data, mdia.pos + mdia.hdr, mdia.pos + mdia.size - 1, 'mdhd')
          if mdhd then
            local ts = read_u32be(data, mdhd.pos + mdhd.hdr + 12)
            if ts and ts > 0 then info.timescale = ts end
          end
          local minf = find_box(data, mdia.pos + mdia.hdr, mdia.pos + mdia.size - 1, 'minf')
          if minf and is_video then
            local stbl = find_box(data, minf.pos + minf.hdr, minf.pos + minf.size - 1, 'stbl')
            if stbl then walk_stbl(stbl.pos + stbl.hdr, stbl.pos + stbl.size - 1) end
          end
        end
      end
    end
  end
  find_trak(moov.pos + moov.hdr, moov.pos + moov.size - 1)
  if #info.frames == 0 then return nil, 'MP4 file has no readable video samples' end
  return info
end

return M
