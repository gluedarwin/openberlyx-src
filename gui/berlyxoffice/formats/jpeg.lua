-- jpeg.lua - baseline JPEG encoder and decoder (pure Lua, no C, no FFI).
-- Encoder: baseline sequential, 8-bit, 4:4:4 (or single-channel greyscale),
-- standard Annex K quantisation tables scaled by quality 1..100.
-- Decoder: baseline sequential (SOF0), 8-bit, greyscale or YCbCr, any
-- sampling factors 1..4, restart intervals. Progressive (SOF2), arithmetic
-- coded and CMYK/YCCK files are rejected with a clear message.
local C = require('compat')
local bit = C.bit

local M = {}

local zigzag = {
  1, 2, 6, 7, 15, 16, 28, 29, 3, 5, 8, 14, 17, 27, 30, 43,
  4, 9, 13, 18, 26, 31, 42, 44, 10, 12, 19, 25, 32, 41, 45, 54,
  11, 20, 24, 33, 40, 46, 53, 55, 21, 23, 34, 39, 47, 52, 56, 61,
  22, 35, 38, 48, 51, 57, 60, 62, 36, 37, 49, 50, 58, 59, 63, 64,
}

local qlum = {
  16, 11, 10, 16, 24, 40, 51, 61,
  12, 12, 14, 19, 26, 58, 60, 55,
  14, 13, 16, 24, 40, 57, 69, 56,
  14, 17, 22, 29, 51, 87, 80, 62,
  18, 22, 37, 56, 68, 109, 103, 77,
  24, 35, 55, 64, 81, 104, 113, 92,
  49, 64, 78, 87, 103, 121, 120, 101,
  72, 92, 95, 98, 112, 100, 103, 99,
}
local qchr = {
  17, 18, 24, 47, 99, 99, 99, 99,
  18, 21, 26, 66, 99, 99, 99, 99,
  24, 26, 56, 99, 99, 99, 99, 99,
  47, 66, 99, 99, 99, 99, 99, 99,
  99, 99, 99, 99, 99, 99, 99, 99,
  99, 99, 99, 99, 99, 99, 99, 99,
  99, 99, 99, 99, 99, 99, 99, 99,
  99, 99, 99, 99, 99, 99, 99, 99,
}

local dc_lum_bits = { 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0 }
local dc_chr_bits = { 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0 }
local dc_vals = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }
local ac_lum_bits = { 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 125 }
local ac_chr_bits = { 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 119 }
local ac_lum_vals = {
  0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12,
  0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07,
  0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08,
  0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0,
  0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16,
  0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28,
  0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39,
  0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
  0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
  0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
  0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79,
  0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
  0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98,
  0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
  0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6,
  0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5,
  0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4,
  0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
  0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea,
  0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
  0xf9, 0xfa,
}
local ac_chr_vals = {
  0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21,
  0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71,
  0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91,
  0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0,
  0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34,
  0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26,
  0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38,
  0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
  0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58,
  0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68,
  0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78,
  0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
  0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96,
  0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5,
  0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4,
  0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3,
  0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2,
  0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda,
  0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9,
  0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
  0xf9, 0xfa,
}

-- Build canonical Huffman code table: val -> {code, len}
local function build_codes(bits, vals)
  local codes = {}
  local code, k = 0, 1
  for len = 1, 16 do
    for _ = 1, bits[len] do
      codes[vals[k]] = { code = code, len = len }
      k = k + 1
      code = code + 1
    end
    code = code * 2
  end
  return codes
end
-- Build decode table: tbl[len][code] = val
local function build_decode(bits, vals)
  local tbl = {}
  local code, k = 0, 1
  for len = 1, 16 do
    tbl[len] = {}
    for _ = 1, bits[len] do
      tbl[len][code] = vals[k]
      k = k + 1
      code = code + 1
    end
    code = code * 2
  end
  return tbl
end

local DCL, DCC = build_codes(dc_lum_bits, dc_vals), build_codes(dc_chr_bits, dc_vals)
local ACL, ACC = build_codes(ac_lum_bits, ac_lum_vals), build_codes(ac_chr_bits, ac_chr_vals)

-- Cosine basis: COS[u*8 + x] = C(u)/2 * cos((2x+1)u*pi/16)
local COS = {}
for u = 0, 7 do
  local cu = (u == 0) and (1 / math.sqrt(2)) or 1
  for x = 0, 7 do
    COS[u * 8 + x] = 0.5 * cu * math.cos((2 * x + 1) * u * math.pi / 16)
  end
end

local function scale_quant(base, quality)
  if quality < 1 then quality = 1 elseif quality > 100 then quality = 100 end
  local scale = quality < 50 and math.floor(5000 / quality) or (200 - quality * 2)
  local out = {}
  for i = 1, 64 do
    local v = math.floor((base[i] * scale + 50) / 100)
    if v < 1 then v = 1 elseif v > 255 then v = 255 end
    out[i] = v
  end
  return out
end

-- 2-D forward DCT on 64 values (natural order, centred at -128). Returns 64 coeffs.
local function fdct(block)
  local tmp, out = {}, {}
  for y = 0, 7 do
    for u = 0, 7 do
      local s = 0
      for x = 0, 7 do s = s + block[y * 8 + x + 1] * COS[u * 8 + x] end
      tmp[y * 8 + u + 1] = s
    end
  end
  for u = 0, 7 do
    for v = 0, 7 do
      local s = 0
      for y = 0, 7 do s = s + tmp[y * 8 + u + 1] * COS[v * 8 + y] end
      out[v * 8 + u + 1] = s
    end
  end
  return out
end

local function idct(coef)
  local tmp, out = {}, {}
  for v = 0, 7 do
    for x = 0, 7 do
      local s = 0
      for u = 0, 7 do s = s + coef[v * 8 + u + 1] * COS[u * 8 + x] end
      tmp[v * 8 + x + 1] = s
    end
  end
  for y = 0, 7 do
    for x = 0, 7 do
      local s = 0
      for v = 0, 7 do s = s + tmp[v * 8 + x + 1] * COS[v * 8 + y] end
      out[y * 8 + x + 1] = s
    end
  end
  return out
end

local function category(v)
  if v == 0 then return 0 end
  if v < 0 then v = -v end
  local n = 0
  while v > 0 do n = n + 1; v = math.floor(v / 2) end
  return n
end

-- Bit writer with 0xFF byte stuffing.
local function new_writer()
  local w = { out = {}, buf = 0, n = 0 }
  function w:bit(b)
    self.buf = self.buf * 2 + b
    self.n = self.n + 1
    if self.n == 8 then self:emit(self.buf); self.buf = 0; self.n = 0 end
  end
  function w:emit(byte)
    byte = byte % 256
    self.out[#self.out + 1] = string.char(byte)
    if byte == 255 then self.out[#self.out + 1] = '\0' end
  end
  function w:bits(v, n)
    for i = n - 1, 0, -1 do
      local p = 2 ^ i
      if v >= p then self:bit(1); v = v - p else self:bit(0) end
    end
  end
  function w:flush()
    if self.n > 0 then
      while self.n < 8 do self.buf = self.buf * 2 + 1; self.n = self.n + 1 end
      self:emit(self.buf); self.buf = 0; self.n = 0
    end
    return table.concat(self.out)
  end
  return w
end

local function huff_encode(w, codes, sym)
  local c = codes[sym]
  if not c then error('jpeg: no huffman code for symbol ' .. tostring(sym)) end
  w:bits(c.code, c.len)
end

local function encode_block(w, block, qt, dcl, acl, prevdc)
  -- block: 64 samples (natural order, 0..255, not yet centred)
  local centred = {}
  for i = 1, 64 do centred[i] = block[i] - 128 end
  local f = fdct(centred)
  -- quantise and reorder to zigzag
  local zz = {}
  for k = 1, 64 do
    local n = zigzag[k]
    local q = qt[n]
    local v = f[n] / q
    if v >= 0 then v = math.floor(v + 0.5) else v = -math.floor(-v + 0.5) end
    zz[k] = v
  end
  local diff = zz[1] - prevdc
  local cat = category(diff)
  huff_encode(w, dcl, cat)
  if cat > 0 then
    local v = diff < 0 and (diff + 2 ^ cat - 1) or diff
    w:bits(v, cat)
  end
  -- AC run-length
  local run = 0
  for k = 2, 64 do
    local v = zz[k]
    if v == 0 then
      run = run + 1
    else
      while run >= 16 do
        huff_encode(w, acl, 0xF0)
        run = run - 16
      end
      local c = category(v)
      huff_encode(w, acl, run * 16 + c)
      local bv = v < 0 and (v + 2 ^ c - 1) or v
      w:bits(bv, c)
      run = 0
    end
  end
  if run > 0 then huff_encode(w, acl, 0x00) end
  return zz[1]
end

local function seg(marker, payload)
  return string.char(255, marker) .. C.u16be_body(#payload + 2) .. payload
end

local function dqt_seg(id, qt)
  local t = {}
  for k = 1, 64 do t[k] = string.char(qt[zigzag[k]]) end
  return seg(0xDB, string.char(id) .. table.concat(t))
end

local function dht_seg(cls, id, bits, vals)
  local t = {}
  for i = 1, 16 do t[i] = string.char(bits[i]) end
  for i = 1, #vals do t[#t + 1] = string.char(vals[i]) end
  return seg(0xC4, string.char(cls * 16 + id) .. table.concat(t))
end

function M.encode(img, quality, gray)
  quality = quality or 80
  if type(img) ~= 'table' or not img.data or not img.w or not img.h then
    error('jpeg.encode: image expected')
  end
  local wd, ht = img.w, img.h
  local src = img.data
  local qt0 = scale_quant(qlum, quality)
  local qt1 = scale_quant(qchr, quality)
  -- Component planes, padded to whole 8x8 blocks by edge replication.
  local bw, bh = math.ceil(wd / 8) * 8, math.ceil(ht / 8) * 8
  local Y, Cb, Cr = {}, {}, {}
  for y = 0, bh - 1 do
    local sy = math.min(y, ht - 1)
    for x = 0, bw - 1 do
      local sx = math.min(x, wd - 1)
      local i = (sy * wd + sx) * 4 + 1
      local r, g, b = src:byte(i, i + 2)
      r, g, b = r or 0, g or 0, b or 0
      local idx = y * bw + x + 1
      Y[idx] = 0.299 * r + 0.587 * g + 0.114 * b
      if not gray then
        Cb[idx] = -0.168736 * r - 0.331264 * g + 0.5 * b + 128
        Cr[idx] = 0.5 * r - 0.418688 * g - 0.081312 * b + 128
      end
    end
  end
  local ncomp = gray and 1 or 3
  local header = { '\255\216' }
  header[#header + 1] = seg(0xE0, 'JFIF\0' .. string.char(1, 1, 0, 0, 1, 0, 1, 0, 0))
  header[#header + 1] = dqt_seg(0, qt0)
  if not gray then header[#header + 1] = dqt_seg(1, qt1) end
  local sof = string.char(8) .. C.u16be_body(ht) .. C.u16be_body(wd) .. string.char(ncomp)
  if gray then
    sof = sof .. string.char(1, 0x11, 0)
  else
    sof = sof .. string.char(1, 0x11, 0, 2, 0x11, 1, 3, 0x11, 1)
  end
  header[#header + 1] = seg(0xC0, sof)
  header[#header + 1] = dht_seg(0, 0, dc_lum_bits, dc_vals)
  header[#header + 1] = dht_seg(1, 0, ac_lum_bits, ac_lum_vals)
  if not gray then
    header[#header + 1] = dht_seg(0, 1, dc_chr_bits, dc_vals)
    header[#header + 1] = dht_seg(1, 1, ac_chr_bits, ac_chr_vals)
  end
  local sos = string.char(ncomp)
  if gray then
    sos = sos .. string.char(1, 0)
  else
    sos = sos .. string.char(1, 0, 2, 0x11, 3, 0x11)
  end
  sos = sos .. string.char(0, 63, 0)
  header[#header + 1] = seg(0xDA, sos)
  local w = new_writer()
  local block = {}
  local prevY, prevCb, prevCr = 0, 0, 0
  for by = 0, bh - 1, 8 do
    for bx = 0, bw - 1, 8 do
      for i = 1, 64 do
        local x = bx + ((i - 1) % 8)
        local y = by + math.floor((i - 1) / 8)
        block[i] = Y[y * bw + x + 1]
      end
      prevY = encode_block(w, block, qt0, DCL, ACL, prevY)
      if not gray then
        for i = 1, 64 do
          local x = bx + ((i - 1) % 8)
          local y = by + math.floor((i - 1) / 8)
          block[i] = Cb[y * bw + x + 1]
        end
        prevCb = encode_block(w, block, qt1, DCC, ACC, prevCb)
        for i = 1, 64 do
          local x = bx + ((i - 1) % 8)
          local y = by + math.floor((i - 1) / 8)
          block[i] = Cr[y * bw + x + 1]
        end
        prevCr = encode_block(w, block, qt1, DCC, ACC, prevCr)
      end
    end
  end
  header[#header + 1] = w:flush()
  header[#header + 1] = '\255\217'
  return table.concat(header)
end

-- ---------------------------------------------------------------------------
-- Decoder
-- ---------------------------------------------------------------------------

local function decode_huff(br, tbl)
  local code = 0
  for len = 1, 16 do
    code = code * 2 + br:bit()
    local row = tbl[len]
    if row then
      local v = row[code]
      if v then return v end
    end
  end
  error('jpeg: bad Huffman code')
end

local function receive_extend(br, cat)
  if cat == 0 then return 0 end
  local v = 0
  for _ = 1, cat do v = v * 2 + br:bit() end
  if v < 2 ^ (cat - 1) then v = v - 2 ^ cat + 1 end
  return v
end

local function new_br(data, pos)
  local br = { data = data, pos = pos, cur = 0, n = 0, hit_marker = nil }
  function br:bit()
    if self.n == 0 then
      if self.pos > #self.data then error('jpeg: unexpected end of data') end
      local b = self.data:byte(self.pos)
      self.pos = self.pos + 1
      if b == 0xFF then
        local nb = self.data:byte(self.pos)
        while nb == 0xFF do self.pos = self.pos + 1; nb = self.data:byte(self.pos) end
        if nb == 0x00 then
          self.pos = self.pos + 1
        else
          -- A real marker: leave position at the 0xFF.
          self.pos = self.pos - 1
          self.hit_marker = nb
          return 0
        end
      end
      self.cur = b
      self.n = 8
    end
    self.n = self.n - 1
    return math.floor(self.cur / 2 ^ self.n) % 2
  end
  function br:align() self.n = 0 end
  function br:byte()
    local v = 0
    for _ = 1, 8 do v = v * 2 + self:bit() end
    return v
  end
  return br
end

function M.is_jpeg(s)
  return type(s) == 'string' and #s >= 2 and s:byte(1) == 0xFF and s:byte(2) == 0xD8
end

function M.decode(data)
  if not M.is_jpeg(data) then return nil, 'Not a JPEG file' end
  local qt = {}
  local dc_tbl, ac_tbl = {}, {}
  local frame
  local restart_interval = 0
  local pos = 3
  local exif_note = nil
  local function u16(p) return data:byte(p) * 256 + data:byte(p + 1) end

  -- Decoded component planes: plane[ci][y*width+x], 0..255.
  local planes, compW, compH
  local maxH, maxV = 1, 1

  while pos <= #data do
    -- find marker
    local b = data:byte(pos)
    if b ~= 0xFF then pos = pos + 1
    else
      while data:byte(pos) == 0xFF do pos = pos + 1 end
      local m = data:byte(pos)
      pos = pos + 1
      if not m then break end
      if m == 0xD9 then break end -- EOI
      if m >= 0xD0 and m <= 0xD7 then
        -- stray restart marker; ignore
      elseif m == 0x01 then
        -- TEM
      elseif m == 0xD8 then
        -- SOI
      else
        local len = u16(pos)
        if not len or len < 2 then return nil, 'JPEG file is damaged (bad segment length)' end
        local segStart = pos + 2
        local segEnd = pos + len - 1
        local segData = data:sub(segStart, segEnd)
        if m == 0xDB then -- DQT
          local i = 1
          while i <= #segData do
            local pq = math.floor(segData:byte(i) / 16)
            local tq = segData:byte(i) % 16
            local tbl = {}
            local p = i + 1
            for k = 1, 64 do
              if pq == 0 then
                tbl[zigzag[k]] = segData:byte(p)
                p = p + 1
              else
                tbl[zigzag[k]] = segData:byte(p) * 256 + segData:byte(p + 1)
                p = p + 2
              end
            end
            qt[tq] = tbl
            i = p
          end
        elseif m == 0xC4 then -- DHT
          local i = 1
          while i <= #segData do
            local tc = math.floor(segData:byte(i) / 16)
            local th = segData:byte(i) % 16
            local bits = {}
            local total = 0
            for k = 1, 16 do
              bits[k] = segData:byte(i + k)
              total = total + bits[k]
            end
            local vals = {}
            for k = 1, total do vals[k] = segData:byte(i + 16 + k) end
            local tbl = build_decode(bits, vals)
            if tc == 0 then dc_tbl[th] = tbl else ac_tbl[th] = tbl end
            i = i + 16 + total + 1
          end
        elseif m == 0xC0 or m == 0xC1 then -- SOF0 / SOF1 (extended sequential, 8-bit)
          if frame then return nil, 'JPEG has more than one image' end
          local prec = segData:byte(1)
          if prec ~= 8 then return nil, 'JPEG precision ' .. tostring(prec) .. ' bits is not supported (8-bit only)' end
          local h = segData:byte(2) * 256 + segData:byte(3)
          local w = segData:byte(4) * 256 + segData:byte(5)
          local nc = segData:byte(6)
          if h == 0 or w == 0 then return nil, 'JPEG has an empty image size' end
          if nc == 4 then
            return nil, 'CMYK/YCCK JPEG (4 channels) is not supported; convert it to RGB JPEG first'
          end
          if nc ~= 1 and nc ~= 3 then
            return nil, 'JPEG with ' .. tostring(nc) .. ' colour channels is not supported'
          end
          local comps = {}
          for k = 1, nc do
            local o = 7 + (k - 1) * 3
            local id = segData:byte(o)
            local hv = segData:byte(o + 1)
            local tq = segData:byte(o + 2)
            local ch, cv = math.floor(hv / 16), hv % 16
            if ch < 1 or cv < 1 or ch > 4 or cv > 4 then
              return nil, 'JPEG sampling factors are not supported'
            end
            comps[k] = { id = id, h = ch, v = cv, tq = tq }
            if ch > maxH then maxH = ch end
            if cv > maxV then maxV = cv end
          end
          frame = { w = w, h = h, nc = nc, comps = comps }
        elseif m == 0xC2 or m == 0xC3 or (m >= 0xC5 and m <= 0xCF and m ~= 0xC4 and m ~= 0xC8 and m ~= 0xCC) then
          if m == 0xC2 then
            return nil, 'Progressive JPEG is not supported; save the image as baseline JPEG (or PNG)'
          end
          return nil, 'This JPEG uses an unsupported coding method (SOF ' .. string.format('0x%02X', m) .. '); use baseline JPEG'
        elseif m == 0xDD then -- DRI
          restart_interval = segData:byte(1) * 256 + segData:byte(2)
        elseif m == 0xDA then -- SOS
          if not frame then return nil, 'JPEG scan appears before the frame header' end
          local ns = segData:byte(1)
          local scomps = {}
          for k = 1, ns do
            local o = 2 + (k - 1) * 2
            local cid = segData:byte(o)
            local tdta = segData:byte(o + 1)
            local td, ta = math.floor(tdta / 16), tdta % 16
            local ci
            for j = 1, frame.nc do if frame.comps[j].id == cid then ci = j end end
            if not ci then return nil, 'JPEG scan refers to an unknown component' end
            scomps[k] = { ci = ci, td = td, ta = ta }
          end
          local ss, se = segData:byte(1 + ns * 2 + 1), segData:byte(1 + ns * 2 + 2)
          if ss ~= 0 or se ~= 63 then
            return nil, 'Progressive or spectral-selection JPEG is not supported; use baseline JPEG'
          end
          if not planes then
            planes, compW, compH = {}, {}, {}
            for i = 1, frame.nc do
              local c = frame.comps[i]
              local cw = math.ceil(frame.w * c.h / maxH)
              local chh = math.ceil(frame.h * c.v / maxV)
              compW[i], compH[i] = cw, chh
              local bw = math.ceil(cw / 8) * 8
              local bh = math.ceil(chh / 8) * 8
              planes[i] = { bw = bw, bh = bh, w = cw, h = chh,
                bwb = math.ceil(cw / 8), bhb = math.ceil(chh / 8), data = {} }
            end
          end
          local br = new_br(data, segEnd + 1)
          local preds = {}
          for i = 1, frame.nc do preds[i] = 0 end
          local interleaved = ns > 1
          local function decode_block(ci, td, ta, qtab, bx0, by0)
            local c = frame.comps[ci]
            local p = planes[ci]
            local block = {}
            for i = 1, 64 do block[i] = 0 end
            local t = decode_huff(br, dc_tbl[td])
            local diff = receive_extend(br, t)
            preds[ci] = preds[ci] + diff
            block[1] = preds[ci] * qtab[1]
            local k = 2
            while k <= 64 do
              local rs = decode_huff(br, ac_tbl[ta])
              if rs == 0 then break end
              local r = math.floor(rs / 16)
              local s = rs % 16
              if s == 0 then
                if r == 15 then k = k + 16 else break end
              else
                k = k + r
                if k > 64 then break end
                local v = receive_extend(br, s)
                local n = zigzag[k]
                block[n] = v * qtab[n]
                k = k + 1
              end
            end
            local pix = idct(block)
            for yy = 0, 7 do
              local py = by0 * 8 + yy
              if py < p.bh then
                for xx = 0, 7 do
                  local px = bx0 * 8 + xx
                  if px < p.bw then
                    local v = math.floor(pix[yy * 8 + xx + 1] + 128 + 0.5)
                    if v < 0 then v = 0 elseif v > 255 then v = 255 end
                    p.data[py * p.bw + px + 1] = v
                  end
                end
              end
            end
          end
          local mcuCount = 0
          if interleaved then
            local mcuW = maxH * 8
            local mcuH = maxV * 8
            local mcusX = math.ceil(frame.w / mcuW)
            local mcusY = math.ceil(frame.h / mcuH)
            local total = mcusX * mcusY
            for m = 0, total - 1 do
              if restart_interval > 0 and m > 0 and m % restart_interval == 0 then
                br:align()
                -- skip to RST marker
                while br.pos <= #data and data:byte(br.pos) ~= 0xFF do br.pos = br.pos + 1 end
                while br.pos <= #data and data:byte(br.pos) == 0xFF do br.pos = br.pos + 1 end
                br.pos = br.pos + 1
                br.hit_marker = nil
                br.n = 0
                for i = 1, frame.nc do preds[i] = 0 end
              end
              local mx, my = m % mcusX, math.floor(m / mcusX)
              for _, sc in ipairs(scomps) do
                local c = frame.comps[sc.ci]
                local p = planes[sc.ci]
                local qtab = qt[c.tq]
                for v = 0, c.v - 1 do
                  for h = 0, c.h - 1 do
                    local bx0 = mx * c.h + h
                    local by0 = my * c.v + v
                    if bx0 < p.bwb and by0 < p.bhb then
                      decode_block(sc.ci, sc.td, sc.ta, qtab, bx0, by0)
                    else
                      -- Still must consume the entropy data for padded MCU blocks.
                      decode_block(sc.ci, sc.td, sc.ta, qtab, bx0 + 10000, by0 - 10000)
                    end
                  end
                end
              end
              mcuCount = mcuCount + 1
            end
          else
            local sc = scomps[1]
            local c = frame.comps[sc.ci]
            local p = planes[sc.ci]
            local qtab = qt[c.tq]
            local total = p.bwb * p.bhb
            for m = 0, total - 1 do
              if restart_interval > 0 and m > 0 and m % restart_interval == 0 then
                br:align()
                while br.pos <= #data and data:byte(br.pos) ~= 0xFF do br.pos = br.pos + 1 end
                while br.pos <= #data and data:byte(br.pos) == 0xFF do br.pos = br.pos + 1 end
                br.pos = br.pos + 1
                br.hit_marker = nil
                br.n = 0
                preds[sc.ci] = 0
              end
              decode_block(sc.ci, sc.td, sc.ta, qtab, m % p.bwb, math.floor(m / p.bwb))
            end
          end
          -- advance pos past scan data: find next marker after segEnd
          local q = segEnd + 1
          while q <= #data do
            if data:byte(q) == 0xFF then
              local nb = data:byte(q + 1)
              if nb and nb ~= 0x00 and not (nb >= 0xD0 and nb <= 0xD7) and nb ~= 0xFF then break end
            end
            q = q + 1
          end
          pos = q
          -- continue outer loop; if all components decoded and non-interleaved done
        elseif m == 0xE1 then
          local head = segData:sub(1, 6)
          if head == 'Exif\0\0' then exif_note = true end
        end
        if m ~= 0xDA then pos = segEnd + 1 end
      end
    end
  end
  if not frame then return nil, 'JPEG has no image frame (SOF0 missing)' end
  if not planes then return nil, 'JPEG has no image scan (SOS missing)' end

  local w, h, nc = frame.w, frame.h, frame.nc
  local out = {}
  local function sample(ci, x, y)
    local p = planes[ci]
    if not p then return 128 end
    local c = frame.comps[ci]
    local sx = math.floor(x * c.h / maxH)
    local sy = math.floor(y * c.v / maxV)
    if sx < 0 then sx = 0 elseif sx >= p.w then sx = p.w - 1 end
    if sy < 0 then sy = 0 elseif sy >= p.h then sy = p.h - 1 end
    local v = p.data[sy * p.bw + sx + 1]
    return v or 128
  end
  local function clamp(v)
    v = math.floor(v + 0.5)
    if v < 0 then return 0 elseif v > 255 then return 255 end
    return v
  end
  if nc == 1 then
    for y = 0, h - 1 do
      for x = 0, w - 1 do
        local g = clamp(sample(1, x, y))
        out[#out + 1] = string.char(g, g, g, 255)
      end
    end
  else
    for y = 0, h - 1 do
      for x = 0, w - 1 do
        local Y = sample(1, x, y)
        local cb = sample(2, x, y) - 128
        local cr = sample(3, x, y) - 128
        local r = clamp(Y + 1.402 * cr)
        local g = clamp(Y - 0.344136 * cb - 0.714136 * cr)
        local b = clamp(Y + 1.772 * cb)
        out[#out + 1] = string.char(r, g, b, 255)
      end
    end
  end
  return { w = w, h = h, data = table.concat(out) }
end

return M
