-- png.lua - PNG encoder/decoder (8-bit greyscale, RGB, indexed, RGBA).
-- Uses pure-Lua zlib deflate/inflate; filters 0-4 supported on read; Adam7
-- interlaced files are rejected with a clear message.
local compat = require('compat')
local deflate = require('deflate')
local crcmod = require('crc32')
local image = require('image')
local u32be, read_u32be = compat.u32be, compat.read_u32be
local M = {}

local SIG = '\137PNG\r\n\26\n'

local function chunk(tag, data)
  return u32be(#data) .. tag .. data .. u32be(crcmod.compute(tag .. data))
end

-- Encode an RGBA image as PNG. Options: {split=number (IDAT chunk size)}
function M.encode(img, opts)
  opts = opts or {}
  local w, h = img.w, img.h
  if w < 1 or h < 1 or w > 8192 or h > 8192 then return nil, 'PNG size out of range' end
  local rows = {}
  local data = img.data
  for y = 0, h - 1 do
    local i = y * w * 4 + 1
    rows[#rows + 1] = '\0' .. data:sub(i, i + w * 4 - 1)
  end
  local raw = table.concat(rows)
  local z = deflate.deflate_zlib(raw, opts.level)
  local ihdr = u32be(w) .. u32be(h) .. string.char(8, 6, 0, 0, 0) -- 8-bit RGBA
  local out = {SIG, chunk('IHDR', ihdr)}
  local split = opts.split or 16384
  local p = 1
  while p <= #z do
    out[#out + 1] = chunk('IDAT', z:sub(p, p + split - 1))
    p = p + split
  end
  out[#out + 1] = chunk('IEND', '')
  return table.concat(out)
end

local function paeth(a, b, c)
  local p = a + b - c
  local pa, pb, pc = math.abs(p - a), math.abs(p - b), math.abs(p - c)
  if pa <= pb and pa <= pc then return a elseif pb <= pc then return b else return c end
end

function M.decode(data)
  if type(data) ~= 'string' or #data < 8 or data:sub(1, 8) ~= SIG then return nil, 'Not a PNG file' end
  local pos = 9
  local w, h, depth, ctype, interlace, plte, trns
  local idat = {}
  while pos <= #data do
    if pos + 7 > #data then return nil, 'Truncated PNG chunk' end
    local len = read_u32be(data, pos)
    local tag = data:sub(pos + 4, pos + 7)
    if pos + 11 + len > #data then return nil, 'Truncated PNG chunk data' end
    local body = data:sub(pos + 8, pos + 7 + len)
    local crc = read_u32be(data, pos + 8 + len)
    if crc ~= crcmod.compute(tag .. body) then return nil, 'PNG CRC mismatch in ' .. tag end
    if tag == 'IHDR' then
      if len ~= 13 then return nil, 'Bad PNG IHDR' end
      w, h = read_u32be(body, 1), read_u32be(body, 5)
      depth, ctype, interlace = body:byte(9, 11)
    elseif tag == 'PLTE' then plte = body
    elseif tag == 'tRNS' then trns = body
    elseif tag == 'IDAT' then idat[#idat + 1] = body
    elseif tag == 'IEND' then break
    end
    pos = pos + 12 + len
  end
  if not w then return nil, 'PNG has no IHDR chunk' end
  if w < 1 or h < 1 or w > 16384 or h > 16384 then return nil, 'PNG dimensions are unsupported' end
  if interlace == 1 then return nil, 'Interlaced (Adam7) PNG files are not supported. Save a non-interlaced copy.' end
  if interlace ~= 0 then return nil, 'Unknown PNG interlace method' end
  if depth ~= 8 then return nil, 'Only 8-bit PNG files are supported (this file uses ' .. depth .. '-bit)' end
  local channels
  if ctype == 0 then channels = 1
  elseif ctype == 2 then channels = 3
  elseif ctype == 3 then channels = 1
  elseif ctype == 4 then channels = 2
  elseif ctype == 6 then channels = 4
  else return nil, 'Unsupported PNG colour type ' .. tostring(ctype) end
  if ctype == 3 and not plte then return nil, 'Indexed PNG is missing its palette' end
  if #idat == 0 then return nil, 'PNG has no image data' end
  local raw, err = deflate.inflate_zlib(table.concat(idat))
  if not raw then return nil, 'PNG image data is corrupt: ' .. tostring(err) end
  local stride = w * channels
  if #raw < (stride + 1) * h then return nil, 'PNG image data is too short' end
  -- Unfilter
  local prev = string.rep('\0', stride)
  local out = image.new(w, h, 0, 0, 0, 255)
  local pixels = {}
  local bp = 1
  local r, g, b, a
  for y = 0, h - 1 do
    local base = y * (stride + 1)
    local ft = raw:byte(base + 1)
    local line = {raw:byte(base + 2, base + 1 + stride)}
    if ft == 1 then
      for i = channels + 1, stride do line[i] = (line[i] + line[i - channels]) % 256 end
    elseif ft == 2 then
      local pb = prev:byte()
      for i = 1, stride do line[i] = (line[i] + prev:byte(i)) % 256 end
    elseif ft == 3 then
      for i = 1, stride do
        local left = i > channels and line[i - channels] or 0
        line[i] = (line[i] + math.floor((left + prev:byte(i)) / 2)) % 256
      end
    elseif ft == 4 then
      for i = 1, stride do
        local left = i > channels and line[i - channels] or 0
        local up = prev:byte(i)
        local ul = i > channels and prev:byte(i - channels) or 0
        line[i] = (line[i] + paeth(left, up, ul)) % 256
      end
    elseif ft ~= 0 then
      return nil, 'Unknown PNG filter type ' .. tostring(ft)
    end
    prev = string.char(compat.unpack(line))
    for x = 0, w - 1 do
      local o = x * channels + 1
      if ctype == 0 then r, g, b, a = line[o], line[o], line[o], 255
      elseif ctype == 2 then r, g, b, a = line[o], line[o + 1], line[o + 2], 255
      elseif ctype == 3 then
        local idx = line[o]
        local pr, pg, pb = plte:byte(idx * 3 + 1, idx * 3 + 3)
        r, g, b = pr or 0, pg or 0, pb or 0
        a = trns and trns:byte(idx + 1) or 255
      elseif ctype == 4 then r, g, b, a = line[o], line[o], line[o], line[o + 1]
      else r, g, b, a = line[o], line[o + 1], line[o + 2], line[o + 3] end
      pixels[bp], pixels[bp + 1], pixels[bp + 2], pixels[bp + 3] = r, g, b, a
      bp = bp + 4
    end
  end
  out.data = string.char(compat.unpack(pixels))
  return out
end

-- Encode an indexed (palette) PNG from an RGBA image by quantising to a
-- fixed 6x6x6 web palette plus greys. Used by the self-test.
function M.encode_indexed(img)
  local palette, map = {}, {}
  local function add(r, g, b)
    local key = r * 65536 + g * 256 + b
    local idx = map[key]
    if not idx then
      idx = math.floor(#palette / 3)
      palette[#palette + 1] = string.char(r, g, b)
      map[key] = idx
    end
    return idx
  end
  local rows = {}
  for y = 0, img.h - 1 do
    local row = {'\0'}
    for x = 0, img.w - 1 do
      local r, g, b = image.get(img, x, y)
      local function q(v) return math.floor(math.floor(v / 51 + 0.5) * 51) end
      local idx = add(q(r), q(g), q(b))
      if idx > 255 then return nil, 'Palette overflow' end
      row[#row + 1] = string.char(idx)
    end
    rows[#rows + 1] = table.concat(row)
  end
  local z = deflate.deflate_zlib(table.concat(rows))
  local ihdr = u32be(img.w) .. u32be(img.h) .. string.char(8, 3, 0, 0, 0)
  return table.concat({SIG, chunk('IHDR', ihdr), chunk('PLTE', table.concat(palette)),
    chunk('IDAT', z), chunk('IEND', '')})
end
return M
