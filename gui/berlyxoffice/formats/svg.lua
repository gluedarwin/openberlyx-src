-- svg.lua - SVG document subset: shapes, paths, polygons, groups, fills,
-- strokes, viewBox. Import rasterises onto an RGBA image; export writes each
-- Kesh layer as a <g> group holding an embedded PNG image.
local xml = require('xml')
local image = require('image')
local png = require('png')

local M = {}

local function parse_color(s)
  if not s or s == 'none' or s == 'transparent' then return nil end
  s = s:match('^%s*(.-)%s*$')
  local hex = s:match('^#(%x%x%x%x%x%x)$')
  if hex then return tonumber(hex:sub(1, 2), 16), tonumber(hex:sub(3, 4), 16), tonumber(hex:sub(5, 6), 16) end
  hex = s:match('^#(%x%x%x)$')
  if hex then
    return tonumber(hex:sub(1, 1) .. hex:sub(1, 1), 16), tonumber(hex:sub(2, 2) .. hex:sub(2, 2), 16),
      tonumber(hex:sub(3, 3) .. hex:sub(3, 3), 16)
  end
  local r, g, b = s:match('^rgb%(%s*(%d+)%s*,%s*(%d+)%s*,%s*(%d+)%s*%)$')
  if r then return tonumber(r), tonumber(g), tonumber(b) end
  local names = {black = {0, 0, 0}, white = {255, 255, 255}, red = {255, 0, 0}, green = {0, 128, 0},
    blue = {0, 0, 255}, yellow = {255, 255, 0}, gray = {128, 128, 128}, grey = {128, 128, 128},
    orange = {255, 165, 0}, purple = {128, 0, 128}, cyan = {0, 255, 255}, magenta = {255, 0, 255}}
  local c = s:lower():match('^([%a]+)$')
  if c and names[c] then return names[c][1], names[c][2], names[c][3] end
  return nil
end

local function parse_transform(s)
  -- Supports translate(x[,y]), scale(x[,y]), rotate(deg). Returns function.
  local ops = {}
  if not s then return nil end
  for fn, args in s:gmatch('(%a+)%s*%(([^%)]*%)?[^%)]*)%)') do
    local nums = {}
    for n in args:gmatch('%-?[%d%.]+') do nums[#nums + 1] = tonumber(n) end
    if fn == 'translate' then ops[#ops + 1] = {fn = fn, x = nums[1] or 0, y = nums[2] or 0}
    elseif fn == 'scale' then ops[#ops + 1] = {fn = fn, x = nums[1] or 1, y = nums[2] or nums[1] or 1}
    elseif fn == 'rotate' then ops[#ops + 1] = {fn = fn, a = nums[1] or 0} end
  end
  if #ops == 0 then return nil end
  return function(x, y)
    for _, op in ipairs(ops) do
      if op.fn == 'translate' then x, y = x + op.x, y + op.y
      elseif op.fn == 'scale' then x, y = x * op.x, y * op.y
      elseif op.fn == 'rotate' then
        local a = math.rad(op.a)
        x, y = x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a)
      end
    end
    return x, y
  end
end

-- Parse path data (M,L,H,V,C,Q,Z absolute and relative) into polygons.
local function flatten_path(d, tf)
  local polys, cur, x, y, startx, starty = {}, nil, 0, 0, 0, 0
  local function add(px, py)
    local nx, ny = px, py
    if tf then nx, ny = tf(nx, ny) end
    cur[#cur + 1] = {x = nx, y = ny}
  end
  local tokens = {}
  for tok in (d:gsub('([MmLlHhVvCcQqZz])', ' %1 '):gsub('([%d%.])%-', '%1 -')):gmatch('%S+') do
    tokens[#tokens + 1] = tok
  end
  local i, cmd = 1, nil
  local function num()
    local t = tokens[i]
    if not t then return nil end
    i = i + 1
    return tonumber(t:match('%-?%d*%.?%d+[eE]?[%-%d]*'))
  end
  while i <= #tokens do
    local t = tokens[i]
    if t:match('^[MmLlHhVvCcQqZz]$') then cmd = t; i = i + 1 end
    local nx, ny
    if cmd == 'Z' or cmd == 'z' then
      if cur and #cur > 2 then cur[#cur + 1] = cur[1]; polys[#polys + 1] = cur end
      cur, x, y = nil, startx, starty
      cmd = nil
    elseif cmd == 'M' or cmd == 'm' then
      local a, b = num(), num()
      if not a then break end
      if cur and #cur > 2 then polys[#polys + 1] = cur end
      cur = {}
      if cmd == 'm' then x, y = x + a, y + (b or 0) else x, y = a, b or 0 end
      startx, starty = x, y
      add(x, y)
      cmd = (cmd == 'M') and 'L' or 'l'
    elseif cmd == 'L' or cmd == 'l' then
      local a, b = num(), num()
      if not a then break end
      if cmd == 'l' then x, y = x + a, y + (b or 0) else x, y = a, b or 0 end
      add(x, y)
    elseif cmd == 'H' or cmd == 'h' then
      local a = num()
      if not a then break end
      x = (cmd == 'h') and (x + a) or a
      add(x, y)
    elseif cmd == 'V' or cmd == 'v' then
      local a = num()
      if not a then break end
      y = (cmd == 'v') and (y + a) or a
      add(x, y)
    elseif cmd == 'C' or cmd == 'c' then
      local x1, y1, x2, y2, x3, y3 = num(), num(), num(), num(), num(), num()
      if not x3 then break end
      local bx, by = x, y
      if cmd == 'c' then x1, y1, x2, y2, x3, y3 = x + x1, y + y1, x + x2, y + y2, x + x3, y + y3 end
      for s = 1, 8 do
        local t = s / 8
        local mt = 1 - t
        local px = mt ^ 3 * bx + 3 * mt * mt * t * x1 + 3 * mt * t * t * x2 + t ^ 3 * x3
        local py = mt ^ 3 * by + 3 * mt * mt * t * y1 + 3 * mt * t * t * y2 + t ^ 3 * y3
        add(px, py)
      end
      x, y = x3, y3
    elseif cmd == 'Q' or cmd == 'q' then
      local x1, y1, x2, y2 = num(), num(), num(), num()
      if not x2 then break end
      local bx, by = x, y
      if cmd == 'q' then x1, y1, x2, y2 = x + x1, y + y1, x + x2, y + y2 end
      for s = 1, 6 do
        local t = s / 6
        local mt = 1 - t
        local px = mt * mt * bx + 2 * mt * t * x1 + t * t * x2
        local py = mt * mt * by + 2 * mt * t * y1 + t * t * y2
        add(px, py)
      end
      x, y = x2, y2
    else
      -- Unknown command: skip token to avoid an infinite loop.
      i = i + 1
    end
  end
  if cur and #cur > 2 then polys[#polys + 1] = cur end
  return polys
end

local function num_attr(node, name, default)
  local v = xml.attr(node, name)
  if not v then return default end
  return tonumber(v:match('%-?[%d%.]+')) or default
end

local function draw_node(node, img, tx, ty, sx, sy, inherited)
  if node.type ~= 'element' then return end
  local name = xml.localname(node.name)
  local style = {}
  for k, v in pairs(inherited or {}) do style[k] = v end
  local fill = xml.attr(node, 'fill')
  local stroke = xml.attr(node, 'stroke')
  if fill then style.fill = fill end
  if stroke then style.stroke = stroke end
  local sw = xml.attr(node, 'stroke-width')
  if sw then style['stroke-width'] = tonumber(sw) end
  local op = xml.attr(node, 'opacity')
  local tf = parse_transform(xml.attr(node, 'transform'))
  local function map(x, y)
    x, y = (x - tx) * sx, (y - ty) * sy
    if tf then x, y = tf(x, y) end
    return x, y
  end
  if name == 'svg' then
    for _, c in ipairs(node.children) do draw_node(c, img, tx, ty, sx, sy, style) end
    return
  end
  if name == 'g' then
    for _, c in ipairs(node.children) do draw_node(c, img, tx, ty, sx, sy, style) end
    return
  end
  if name == 'defs' or name == 'title' or name == 'desc' then return end
  local fr, fg, fb = parse_color(style.fill)
  local sr, sg, sb = parse_color(style.stroke)
  local alpha = tonumber(op) or 1
  local swidth = math.max(1, math.floor((tonumber(style['stroke-width']) or 1) * math.min(sx, sy) + 0.5))
  local falpha = math.floor(255 * alpha + 0.5)
  local salpha = math.floor(255 * alpha + 0.5)
  local function render(polys)
    if fr then
      for _, poly in ipairs(polys) do image.fill_polygon(img, poly, fr, fg, fb, falpha) end
    end
    if sr then
      for _, poly in ipairs(polys) do
        for i = 1, #poly do
          local a, b = poly[i], poly[(i % #poly) + 1]
          image.line(img, a.x, a.y, b.x, b.y, sr, sg, sb, salpha, swidth)
        end
      end
    end
  end
  if name == 'rect' then
    local x, y = num_attr(node, 'x', 0), num_attr(node, 'y', 0)
    local w, h = num_attr(node, 'width', 0), num_attr(node, 'height', 0)
    local p = {}
    for _, c in ipairs({{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}}) do
      local px, py = map(c[1], c[2])
      p[#p + 1] = {x = px, y = py}
    end
    render({p})
  elseif name == 'circle' or name == 'ellipse' then
    local cx, cy = num_attr(node, 'cx', 0), num_attr(node, 'cy', 0)
    local rx = num_attr(node, name == 'circle' and 'r' or 'rx', 0)
    local ry = num_attr(node, name == 'circle' and 'r' or 'ry', 0)
    local p = {}
    for i = 0, 47 do
      local a = i / 48 * math.pi * 2
      local px, py = map(cx + math.cos(a) * rx, cy + math.sin(a) * ry)
      p[#p + 1] = {x = px, y = py}
    end
    render({p})
  elseif name == 'line' then
    local x1, y1 = map(num_attr(node, 'x1', 0), num_attr(node, 'y1', 0))
    local x2, y2 = map(num_attr(node, 'x2', 0), num_attr(node, 'y2', 0))
    if sr then image.line(img, x1, y1, x2, y2, sr, sg, sb, salpha, swidth) end
  elseif name == 'polygon' or name == 'polyline' then
    local pts, nums = {}, {}
    for n in (xml.attr(node, 'points') or ''):gmatch('%-?[%d%.]+') do nums[#nums + 1] = tonumber(n) end
    for i = 1, #nums - 1, 2 do
      local px, py = map(nums[i], nums[i + 1])
      pts[#pts + 1] = {x = px, y = py}
    end
    if name == 'polygon' then render({pts})
    elseif sr then
      for i = 1, #pts - 1 do image.line(img, pts[i].x, pts[i].y, pts[i + 1].x, pts[i + 1].y, sr, sg, sb, salpha, swidth) end
    end
  elseif name == 'path' then
    local polys = flatten_path(xml.attr(node, 'd') or '', map)
    render(polys)
  elseif name == 'image' then
    -- Embedded PNG data URI (used by Kesh's own SVG export).
    local href = xml.attr(node, 'href') or xml.attr(node, 'xlink:href')
    local b64 = href and href:match('^data:image/png;base64,(.+)$')
    if b64 then
      local compat = require('compat')
      local sub = png.decode(compat.b64decode(b64))
      if sub then
        local x, y = map(num_attr(node, 'x', 0), num_attr(node, 'y', 0))
        local w = num_attr(node, 'width', sub.w)
        local h = num_attr(node, 'height', sub.h)
        local scaled = (w ~= sub.w or h ~= sub.h) and image.resize_nearest(sub, math.max(1, math.floor(w)), math.max(1, math.floor(h))) or sub
        image.blit(img, scaled, math.floor(x), math.floor(y), alpha)
      end
    end
  end
end

function M.rasterize(data, width, height)
  local doc, err = xml.parse(data)
  if not doc then return nil, 'Invalid SVG: ' .. tostring(err) end
  local root = xml.child(doc, 'svg')
  if not root then return nil, 'SVG file has no <svg> element' end
  local vb = xml.attr(root, 'viewBox')
  local vx, vy, vw, vh = 0, 0, nil, nil
  if vb then
    local nums = {}
    for n in vb:gmatch('%-?[%d%.]+') do nums[#nums + 1] = tonumber(n) end
    vx, vy, vw, vh = nums[1] or 0, nums[2] or 0, nums[3], nums[4]
  end
  local rw = tonumber((xml.attr(root, 'width') or ''):match('%d+%.?%d*')) or vw or width or 256
  local rh = tonumber((xml.attr(root, 'height') or ''):match('%d+%.?%d*')) or vh or height or 256
  local outw = width or math.floor(rw)
  local outh = height or math.floor(rh)
  if outw < 1 or outh < 1 or outw > 4096 or outh > 4096 then return nil, 'SVG size out of range' end
  vw, vh = vw or rw, vh or rh
  if vw <= 0 or vh <= 0 then return nil, 'SVG viewBox is invalid' end
  local img = image.new(outw, outh, 0, 0, 0, 0)
  local sx, sy = outw / vw, outh / vh
  for _, c in ipairs(root.children) do draw_node(c, img, vx, vy, sx, sy, {fill = 'black', stroke = 'none'}) end
  return img
end

function M.describe()
  return 'SVG subset: rect, circle, ellipse, line, polyline, polygon, path (M/L/H/V/C/Q/Z), g, group transforms (translate/scale/rotate), fill/stroke/opacity, viewBox, embedded PNG images'
end
return M
