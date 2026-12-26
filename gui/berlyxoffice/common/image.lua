-- image.lua - shared RGBA raster image model.
-- An image is {w=number, h=number, data=string} where data holds w*h*4 bytes
-- in row-major order: R, G, B, A.
local M = {}

function M.new(w, h, r, g, b, a)
  w, h = math.floor(w), math.floor(h)
  r, g, b, a = r or 255, g or 255, b or 255, a == nil and 255 or a
  return {w = w, h = h, data = string.rep(string.char(r, g, b, a), w * h)}
end

function M.clone(img)
  return {w = img.w, h = img.h, data = img.data}
end

function M.get(img, x, y)
  if x < 0 or y < 0 or x >= img.w or y >= img.h then return 0, 0, 0, 0 end
  local i = (y * img.w + x) * 4 + 1
  return img.data:byte(i, i + 3)
end

function M.set(img, x, y, r, g, b, a)
  if x < 0 or y < 0 or x >= img.w or y >= img.h then return end
  local i = (y * img.w + x) * 4 + 1
  img.data = img.data:sub(1, i - 1) .. string.char(r, g, b, a) .. img.data:sub(i + 4)
end

-- Alpha-over blend one pixel.
function M.blend(img, x, y, r, g, b, a)
  if x < 0 or y < 0 or x >= img.w or y >= img.h or a <= 0 then return end
  local dr, dg, db, da = M.get(img, x, y)
  if a >= 255 or da == 0 then
    local na = a + math.floor(da * (255 - a) / 255)
    if na == 0 then na = 0 end
    M.set(img, x, y, r, g, b, na)
    return
  end
  local sa = a / 255
  local da_ = da / 255
  local oa = sa + da_ * (1 - sa)
  local function ch(s, d)
    if oa <= 0 then return 0 end
    return math.floor((s * sa + d * da_ * (1 - sa)) / oa + 0.5)
  end
  M.set(img, x, y, ch(r, dr), ch(g, dg), ch(b, db), math.floor(oa * 255 + 0.5))
end

function M.fill(img, r, g, b, a) img.data = string.rep(string.char(r, g, b, a == nil and 255 or a), img.w * img.h) end

function M.crop(img, x, y, w, h)
  local out = M.new(w, h, 0, 0, 0, 0)
  for yy = 0, h - 1 do
    for xx = 0, w - 1 do
      local r, g, b, a = M.get(img, x + xx, y + yy)
      M.set(out, xx, yy, r, g, b, a)
    end
  end
  return out
end

function M.resize_nearest(img, w, h)
  local out = M.new(w, h, 0, 0, 0, 0)
  for yy = 0, h - 1 do
    local sy = math.min(img.h - 1, math.floor(yy * img.h / h))
    for xx = 0, w - 1 do
      local sx = math.min(img.w - 1, math.floor(xx * img.w / w))
      local r, g, b, a = M.get(img, sx, sy)
      M.set(out, xx, yy, r, g, b, a)
    end
  end
  return out
end

-- Draw a line with the given RGBA colour (alpha blended). Used by SVG and Kesh.
function M.line(img, x0, y0, x1, y1, r, g, b, a, thick)
  thick = thick or 1
  x0, y0, x1, y1 = math.floor(x0 + 0.5), math.floor(y0 + 0.5), math.floor(x1 + 0.5), math.floor(y1 + 0.5)
  local dx, dy = math.abs(x1 - x0), math.abs(y1 - y0)
  local sx = x0 < x1 and 1 or -1
  local sy = y0 < y1 and 1 or -1
  local err = dx - dy
  local half = math.floor(thick / 2)
  while true do
    for oy = -half, half do
      for ox = -half, half do M.blend(img, x0 + ox, y0 + oy, r, g, b, a) end
    end
    if x0 == x1 and y0 == y1 then break end
    local e2 = err * 2
    if e2 > -dy then err = err - dy; x0 = x0 + sx end
    if e2 < dx then err = err + dx; y0 = y0 + sy end
  end
end

-- Scanline fill of a polygon (list of {x=,y=}). Even-odd rule.
function M.fill_polygon(img, pts, r, g, b, a)
  if #pts < 3 then return end
  local miny, maxy = pts[1].y, pts[1].y
  for _, p in ipairs(pts) do
    if p.y < miny then miny = p.y end
    if p.y > maxy then maxy = p.y end
  end
  miny = math.max(0, math.floor(miny))
  maxy = math.min(img.h - 1, math.ceil(maxy))
  for y = miny, maxy do
    local xs = {}
    local yc = y + 0.5
    for i = 1, #pts do
      local p1, p2 = pts[i], pts[(i % #pts) + 1]
      if (p1.y <= yc and p2.y > yc) or (p2.y <= yc and p1.y > yc) then
        xs[#xs + 1] = p1.x + (yc - p1.y) * (p2.x - p1.x) / (p2.y - p1.y)
      end
    end
    table.sort(xs)
    for i = 1, #xs - 1, 2 do
      local xa = math.max(0, math.ceil(xs[i] - 0.5))
      local xb = math.min(img.w - 1, math.floor(xs[i + 1] - 0.5))
      for x = xa, xb do M.blend(img, x, y, r, g, b, a) end
    end
  end
end

-- Draw source image onto destination with alpha blending (clipped).
function M.blit(dst, src, ox, oy, opacity)
  opacity = opacity == nil and 1 or opacity
  for y = 0, src.h - 1 do
    for x = 0, src.w - 1 do
      local r, g, b, a = M.get(src, x, y)
      if a > 0 then M.blend(dst, ox + x, oy + y, r, g, b, math.floor(a * opacity + 0.5)) end
    end
  end
end

function M.hex(c)
  c = c or 0
  return math.floor(c / 65536) % 256, math.floor(c / 256) % 256, c % 256
end
return M
