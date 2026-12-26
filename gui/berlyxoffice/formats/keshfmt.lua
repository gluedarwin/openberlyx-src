-- keshfmt.lua - native layered raster format (.kesh).
-- Layout (little endian):
--   0  : magic "KESH"
--   4  : uint16 version (1)
--   6  : uint16 flags (0)
--   8  : uint32 meta length
--   12 : meta JSON (document width, height, dpi, background; layers meta)
--   .. : for each layer: uint32 compressed length, uint32 raw length,
--        uint32 CRC32 of raw RGBA, zlib(deflate) compressed RGBA bytes.
local compat = require('compat')
local deflate = require('deflate')
local crcmod = require('crc32')
local serialize = require('serialize')
local image = require('image')
local u16le, u32le, read_u16le, read_u32le = compat.u16le, compat.u32le, compat.read_u16le, compat.read_u32le
local M = {}
M.MAGIC = 'KESH'
M.VERSION = 1

-- doc = {width, height, dpi, background, layers = {{name, visible, opacity, blend, image}}}
function M.encode(doc)
  local meta = {width = doc.width, height = doc.height, dpi = doc.dpi or 96,
    background = doc.background or 0xffffff, version = M.VERSION, layers = {}}
  local blocks = {}
  for i, l in ipairs(doc.layers) do
    meta.layers[i] = {name = l.name or ('Layer ' .. i), visible = l.visible ~= false,
      opacity = l.opacity or 1, blend = l.blend or 'normal'}
    local raw = l.image.data
    local z = deflate.deflate_zlib(raw)
    blocks[#blocks + 1] = u32le(#z) .. u32le(#raw) .. u32le(crcmod.compute(raw)) .. z
  end
  local meta_json = serialize.json_encode(meta)
  return M.MAGIC .. u16le(M.VERSION) .. u16le(0) .. u32le(#meta_json) .. meta_json .. table.concat(blocks)
end

function M.decode(data)
  if type(data) ~= 'string' or #data < 12 or data:sub(1, 4) ~= M.MAGIC then
    return nil, 'Not a Kesh document'
  end
  local ver = read_u16le(data, 5)
  if ver ~= 1 then return nil, 'Unsupported Kesh version ' .. tostring(ver) end
  local mlen = read_u32le(data, 9)
  if 13 + mlen - 1 > #data then return nil, 'Truncated Kesh header' end
  local meta, err = serialize.json_decode(data:sub(13, 12 + mlen))
  if not meta then return nil, 'Corrupt Kesh header: ' .. tostring(err) end
  if type(meta.width) ~= 'number' or type(meta.height) ~= 'number' or meta.width < 1 or meta.height < 1
    or meta.width > 8192 or meta.height > 8192 then
    return nil, 'Kesh document has invalid dimensions'
  end
  local doc = {width = meta.width, height = meta.height, dpi = meta.dpi or 96,
    background = meta.background or 0xffffff, layers = {}}
  local pos = 13 + mlen
  local size = meta.width * meta.height * 4
  for i, lm in ipairs(meta.layers or {}) do
    if pos + 11 > #data then return nil, 'Truncated Kesh layer ' .. i end
    local clen, rlen, crc = read_u32le(data, pos), read_u32le(data, pos + 4), read_u32le(data, pos + 8)
    pos = pos + 12
    if pos + clen - 1 > #data then return nil, 'Truncated Kesh layer data ' .. i end
    if rlen ~= size then return nil, 'Kesh layer ' .. i .. ' has the wrong pixel size' end
    local raw = deflate.inflate_zlib(data:sub(pos, pos + clen - 1))
    if not raw then return nil, 'Kesh layer ' .. i .. ' is corrupt' end
    if #raw ~= rlen or crcmod.compute(raw) ~= crc then return nil, 'Kesh layer ' .. i .. ' failed its checksum' end
    pos = pos + clen
    doc.layers[i] = {name = lm.name or ('Layer ' .. i), visible = lm.visible ~= false,
      opacity = tonumber(lm.opacity) or 1, blend = lm.blend or 'normal',
      image = {w = meta.width, h = meta.height, data = raw}}
  end
  if #doc.layers == 0 then
    doc.layers[1] = {name = 'Background', visible = true, opacity = 1, blend = 'normal',
      image = image.new(doc.width, doc.height, 255, 255, 255, 255)}
  end
  return doc
end
return M
