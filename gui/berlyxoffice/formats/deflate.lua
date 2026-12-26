-- deflate.lua - pure LuaJIT DEFLATE (RFC 1951) and zlib (RFC 1950).
-- Inflate: stored, fixed Huffman and dynamic Huffman blocks.
-- Deflate: LZ77 with hash chains + fixed Huffman block (stored when smaller).
local bit = require('compat').bit
local crc32 = require('crc32')
local band, bor, bxor, rshift, lshift = bit.band, bit.bor, bit.bxor, bit.rshift, bit.lshift
local floor, min, max = math.floor, math.min, math.max
local M = {}

local function fail(msg) error({deflate = msg}, 0) end
local function check(ok, ...)
  if not ok then
    local e = ...
    if type(e) == 'table' and e.deflate then return nil, e.deflate end
    error(e, 0)
  end
  return ...
end

--------------------------------------------------------------------- inflate
local LenBase = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258}
local LenExtra = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0}
local DistBase = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577}
local DistExtra = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13}

local function build_huffman(lengths, n)
  local count, symbols = {}, {}
  for len = 0, 15 do count[len] = 0 end
  for i = 1, n do
    local l = lengths[i]
    if not l or l < 0 or l > 15 then fail('invalid Huffman code length') end
    count[l] = count[l] + 1
  end
  local offs, total = {}, 0
  for len = 1, 15 do
    offs[len] = total
    total = total + count[len]
  end
  if total > 288 then fail('oversubscribed Huffman tree') end
  for i = 1, n do
    local l = lengths[i]
    if l > 0 then
      offs[l] = offs[l] + 1
      symbols[offs[l]] = i - 1
    end
  end
  return {count = count, symbols = symbols}
end

local function decode_sym(h, getbits, br)
  local code, first, index = 0, 0, 0
  for len = 1, 15 do
    code = bor(code, getbits(1))
    local cnt = h.count[len]
    if code - first < cnt then return h.symbols[index + (code - first) + 1] end
    index = index + cnt
    first = lshift(first + cnt, 1)
    code = lshift(code, 1)
  end
  fail('invalid Huffman code in stream')
end

local function inflate_raw(data, pos, size)
  local br = {data = data, pos = pos, bitbuf = 0, bitcnt = 0}
  local function getbits(n)
    while br.bitcnt < n do
      local b = br.data:byte(br.pos)
      if not b or (size and br.pos > pos + size) then fail('unexpected end of compressed data') end
      br.pos = br.pos + 1
      br.bitbuf = bor(br.bitbuf, lshift(b, br.bitcnt))
      br.bitcnt = br.bitcnt + 8
    end
    local v = band(br.bitbuf, lshift(1, n) - 1)
    br.bitbuf = rshift(br.bitbuf, n)
    br.bitcnt = br.bitcnt - n
    return v
  end
  local out, n = {}, 0
  local final = 0
  local fixed_lit, fixed_dist
  repeat
    final = getbits(1)
    local btype = getbits(2)
    if btype == 0 then
      br.bitbuf, br.bitcnt = 0, 0
      local a, b, c, d = data:byte(br.pos, br.pos + 3)
      if not d then fail('truncated stored block') end
      local len = a + b * 256
      local nlen = c + d * 256
      if band(bor(len, nlen), 0xFFFF) ~= 0xFFFF then fail('stored block length check failed') end
      br.pos = br.pos + 4
      if br.pos + len - 1 > #data then fail('truncated stored block data') end
      for i = br.pos, br.pos + len - 1 do
        n = n + 1
        out[n] = data:sub(i, i)
      end
      br.pos = br.pos + len
    else
      local lit, dist
      if btype == 1 then
        if not fixed_lit then
          local ll, dl = {}, {}
          for i = 1, 144 do ll[i] = 8 end   -- symbols 0..143
          for i = 145, 256 do ll[i] = 9 end -- symbols 144..255
          for i = 257, 280 do ll[i] = 7 end -- symbols 256..279
          for i = 281, 288 do ll[i] = 8 end -- symbols 280..287
          for i = 1, 32 do dl[i] = 5 end
          fixed_lit, fixed_dist = build_huffman(ll, 288), build_huffman(dl, 32)
        end
        lit, dist = fixed_lit, fixed_dist
      elseif btype == 2 then
        local hlit, hdist, hclen = getbits(5) + 257, getbits(5) + 1, getbits(4) + 4
        if hlit > 286 or hdist > 30 then fail('dynamic Huffman header out of range') end
        local order = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15}
        local lens = {}
        for i = 1, hclen do lens[order[i]] = getbits(3) end
        for i = 1, 19 do lens[i] = lens[i] or 0 end
        local clh = build_huffman(lens, 19)
        local all = {}
        local i = 1
        while i <= hlit + hdist do
          local sym = decode_sym(clh, getbits)
          if sym < 16 then all[i] = sym; i = i + 1
          elseif sym == 16 then
            if i == 1 then fail('repeat with no previous length') end
            local prev, rep = all[i - 1], getbits(2) + 3
            for _ = 1, rep do all[i] = prev; i = i + 1 end
          elseif sym == 17 then
            local rep = getbits(3) + 3
            for _ = 1, rep do all[i] = 0; i = i + 1 end
          else
            local rep = getbits(7) + 11
            for _ = 1, rep do all[i] = 0; i = i + 1 end
          end
        end
        if i - 1 > hlit + hdist then fail('too many code lengths') end
        local ll, dl = {}, {}
        for k = 1, hlit do ll[k] = all[k] or 0 end
        for k = 1, hdist do dl[k] = all[hlit + k] or 0 end
        if ll[257] == 0 or ll[257] == nil then fail('missing end-of-block code') end
        lit, dist = build_huffman(ll, hlit), build_huffman(dl, hdist)
      else
        fail('invalid deflate block type 3')
      end
      while true do
        local sym = decode_sym(lit, getbits)
        if sym < 256 then
          n = n + 1
          out[n] = string.char(sym)
        elseif sym == 256 then
          break
        elseif sym <= 285 then
          local li = sym - 256
          if sym == 285 then
            local len = 258
            local dsym = decode_sym(dist, getbits)
            if dsym > 29 then fail('invalid distance code') end
            local d = DistBase[dsym + 1] + getbits(DistExtra[dsym + 1])
            if d > n then fail('distance too far back') end
            for _ = 1, len do
              n = n + 1
              out[n] = out[n - d]
            end
          else
            local len = LenBase[li] + getbits(LenExtra[li])
            local dsym = decode_sym(dist, getbits)
            if dsym > 29 then fail('invalid distance code') end
            local d = DistBase[dsym + 1] + getbits(DistExtra[dsym + 1])
            if d > n then fail('distance too far back') end
            for _ = 1, len do
              n = n + 1
              out[n] = out[n - d]
            end
          end
        else
          fail('invalid literal/length code')
        end
      end
    end
  until final == 1
  return table.concat(out), br.pos
end

function M.inflate_raw(data, pos, size)
  local ok, res, endpos = pcall(inflate_raw, data, pos or 1, size)
  if not ok then
    if type(res) == 'table' and res.deflate then return nil, res.deflate end
    return nil, tostring(res)
  end
  return res, endpos
end

function M.inflate_zlib(data)
  if #data < 6 then return nil, 'zlib stream too short' end
  local cmf, flg = data:byte(1, 2)
  if band(cmf, 0x0F) ~= 8 then return nil, 'not a zlib deflate stream' end
  if (cmf * 256 + flg) % 31 ~= 0 then return nil, 'zlib header checksum is invalid' end
  if band(flg, 0x20) ~= 0 then return nil, 'zlib preset dictionary is not supported' end
  local ok, res = pcall(inflate_raw, data, 3)
  if not ok then
    if type(res) == 'table' and res.deflate then return nil, res.deflate end
    return nil, tostring(res)
  end
  return res
end

------------------------------------------------------------------------ deflate
local function bitwriter()
  local out, buf, cnt = {}, 0, 0
  local w = {}
  function w.bits(v, n)
    -- v is unsigned, n low bits written LSB first
    buf = bor(buf, lshift(band(v, lshift(1, n) - 1), cnt))
    cnt = cnt + n
    while cnt >= 8 do
      out[#out + 1] = string.char(band(buf, 0xFF))
      buf = rshift(buf, 8)
      cnt = cnt - 8
    end
  end
  function w.huff(code, n) -- Huffman codes are sent MSB first
    local rev = 0
    for _ = 1, n do
      rev = bor(lshift(rev, 1), band(code, 1))
      code = rshift(code, 1)
    end
    w.bits(rev, n)
  end
  function w.finish()
    if cnt > 0 then out[#out + 1] = string.char(band(buf, 0xFF)) end
    buf, cnt = 0, 0
    return table.concat(out)
  end
  function w.size() return #table.concat(out) + (cnt > 0 and 1 or 0) end
  return w
end

local function reverse_bits(v, n)
  local r = 0
  for _ = 1, n do r = bor(lshift(r, 1), band(v, 1)); v = rshift(v, 1) end
  return r
end

local function fixed_codes()
  local litlen = {}
  for i = 0, 287 do
    local l
    if i <= 143 then l = 8 elseif i <= 255 then l = 9 elseif i <= 279 then l = 7 else l = 8 end
    litlen[i] = l
  end
  local function canonical(lengths, maxsym)
    local count, code = {}, 0
    for l = 0, 15 do count[l] = 0 end
    for i = 0, maxsym do count[lengths[i] or 0] = count[lengths[i] or 0] + 1 end
    local nextc = {}
    for l = 1, 15 do
      code = (code + count[l - 1]) * 2
      nextc[l] = code
    end
    local codes = {}
    for i = 0, maxsym do
      local l = lengths[i] or 0
      if l > 0 then
        codes[i] = {nextc[l], l} -- MSB-first canonical code; w.huff reverses for LSB-first output
        nextc[l] = nextc[l] + 1
      end
    end
    return codes
  end
  local dl = {}
  for i = 0, 31 do dl[i] = 5 end
  return canonical(litlen, 287), canonical(dl, 31)
end
local litcodes, distcodes = fixed_codes()

local function len_code(l)
  if l >= 258 then return 285, 0, 0 end
  for i = 1, 28 do
    local base, extra = LenBase[i], LenExtra[i]
    if l >= base and l < base + lshift(1, extra) then
      return 256 + i, l - base, extra
    end
  end
  return 285, 0, 0
end
local function dist_code(d)
  for i = 1, 30 do
    local base, extra = DistBase[i], DistExtra[i]
    if d >= base and d < base + lshift(1, extra) then
      return i - 1, d - base, extra
    end
  end
  return 29, d - 24577, 13
end

local function deflate_fixed(data)
  local w = bitwriter()
  w.bits(1, 1) -- BFINAL
  w.bits(1, 2) -- BTYPE = 01 fixed
  local n = #data
  local head, prev = {}, {}
  local pos = 1
  local function hash3(i)
    local a, b, c = data:byte(i, i + 2)
    return band(bxor(lshift(a, 8), bxor(lshift(b, 4), c)), 0x7FFF) + 1
  end
  while pos <= n do
    local bestlen, bestdist = 0, 0
    if pos + 2 <= n then
      local h = hash3(pos)
      local cand = head[h]
      prev[pos] = cand
      head[h] = pos
      local chain = 0
      local maxlen = min(258, n - pos + 1)
      while cand and chain < 32 do
        local len = 0
        while len < maxlen and data:byte(cand + len) == data:byte(pos + len) do len = len + 1 end
        if len > bestlen then
          bestlen, bestdist = len, pos - cand
          if len == maxlen then break end
        end
        cand = prev[cand]
        chain = chain + 1
      end
    end
    if bestlen >= 3 then
      local lc, lx, ln = len_code(bestlen)
      local c = litcodes[lc]
      w.huff(c[1], c[2])
      if ln > 0 then w.bits(lx, ln) end
      local dc, dx, dn = dist_code(bestdist)
      local d = distcodes[dc]
      w.huff(d[1], d[2])
      if dn > 0 then w.bits(dx, dn) end
      for k = pos + 1, min(pos + bestlen - 1, n - 2) do
        local h = hash3(k)
        prev[k] = head[h]
        head[h] = k
      end
      pos = pos + bestlen
    else
      local c = litcodes[data:byte(pos)]
      w.huff(c[1], c[2])
      pos = pos + 1
    end
  end
  local eob = litcodes[256]
  w.huff(eob[1], eob[2])
  return w.finish()
end

local function deflate_stored(data)
  local out = {}
  local n, pos = #data, 1
  repeat
    local chunk = min(65535, n - pos + 1)
    local final = (pos + chunk - 1 >= n) and 1 or 0
    if chunk < 0 then chunk = 0 end
    out[#out + 1] = string.char(final, band(chunk, 0xFF), rshift(chunk, 8),
      band(bxor(chunk, 0xFFFF), 0xFF), band(rshift(bxor(chunk, 0xFFFF), 8), 0xFF))
    out[#out + 1] = data:sub(pos, pos + chunk - 1)
    pos = pos + chunk
  until final == 1
  return table.concat(out)
end

function M.deflate_raw(data)
  local fixed = deflate_fixed(data)
  local stored = deflate_stored(data)
  if #stored < #fixed then return stored end
  return fixed
end

function M.deflate_zlib(data, level)
  local raw = (level == 0) and deflate_stored(data) or M.deflate_raw(data)
  local cmf = 0x78
  local flevel = (level == 0) and 0 or 2
  local flg = flevel * 64
  local rem = (cmf * 256 + flg) % 31
  if rem ~= 0 then flg = flg + (31 - rem) end
  local ad = crc32.adler32(data)
  return string.char(cmf, flg) .. raw .. string.char(
    math.floor(ad / 16777216) % 256, math.floor(ad / 65536) % 256,
    math.floor(ad / 256) % 256, ad % 256)
end
return M
