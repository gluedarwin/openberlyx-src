-- kesh.lua - Kesh paint: layered raster graphics editor.
-- Formats: .kesh (native layered), .png, .jpg (flattened raster), .svg
-- (import only, rasterised). All pixel work uses common/image.lua.
local image = require('image')
local keshfmt = require('keshfmt')
local png = require('png')
local jpeg = require('jpeg')
local svg = require('svg')
local fs = require('fs')
local U = require('ui')
local C = require('compat')
local format = require('format')

local M = {}
M.NAME = 'Kesh'

M.caps = {
  {ext = 'kesh', read = 'yes', write = 'yes', note = 'Native layered format: layers, opacity, visibility kept.'},
  {ext = 'png', read = 'yes', write = 'yes', note = '8-bit RGBA. Interlaced (Adam7) and non-8-bit PNG files are rejected.',
    drops = {'layers (flattened)', 'layer names'}},
  {ext = 'jpg', read = 'yes', write = 'yes', note = 'Baseline JPEG. Progressive/arithmetic JPEG and CMYK are rejected.',
    drops = {'layers (flattened)', 'transparency (composited on white)'}},
  {ext = 'svg', read = 'partial', write = 'no',
    note = 'Rasterises basic shapes, paths, groups and embedded PNG. Text, gradients, filters, CSS and fonts are ignored.',
    drops = {'text as text', 'vector editability'}},
}

local MAX_W, MAX_H = 128, 96

function M.new_doc(w, h, bg)
  w, h = w or 64, h or 48
  if w > MAX_W then w = MAX_W end
  if h > MAX_H then h = MAX_H end
  local img = image.new(w, h, 255, 255, 255, 255)
  if bg then image.fill(img, bg[1], bg[2], bg[3], 255) end
  return {width = w, height = h, dpi = 96, background = 0xffffff,
    layers = {{name = 'Background', visible = true, opacity = 1, blend = 'normal', image = img}}}
end

function M.active(doc)
  return doc.layers[doc.active or #doc.layers]
end

-- Composite all visible layers into one RGBA image.
function M.composite(doc)
  local out = image.new(doc.width, doc.height, 0, 0, 0, 0)
  for _, l in ipairs(doc.layers) do
    if l.visible ~= false then
      local op = l.opacity or 1
      if op >= 1 then image.blit(out, l.image, 0, 0, 1)
      else image.blit(out, l.image, 0, 0, op) end
    end
  end
  return out
end

-- Flatten over white for formats without alpha (JPEG).
function M.flatten_white(doc)
  local out = K_white(doc.width, doc.height)
  image.blit(out, M.composite(doc), 0, 0, 1)
  return out
end
function K_white(w, h) return image.new(w, h, 255, 255, 255, 255) end

function M.dab(doc, x, y, radius, r, g, b, a, erase)
  local l = M.active(doc)
  local img = l.image
  radius = radius or 1
  for yy = -radius, radius do
    for xx = -radius, radius do
      if xx * xx + yy * yy <= radius * radius + 1 then
        if erase then image.set(img, x + xx, y + yy, 0, 0, 0, 0)
        else image.blend(img, x + xx, y + yy, r, g, b, a or 255) end
      end
    end
  end
end

function M.stroke(doc, x0, y0, x1, y1, radius, r, g, b, a)
  local dx, dy = x1 - x0, y1 - y0
  local steps = math.max(math.abs(dx), math.abs(dy), 1)
  for i = 0, steps do
    local t = i / steps
    M.dab(doc, math.floor(x0 + dx * t + 0.5), math.floor(y0 + dy * t + 0.5), radius or 1, r, g, b, a)
  end
end

function M.rect(doc, x0, y0, x1, y1, r, g, b, a, filled)
  local l = M.active(doc)
  local img = l.image
  local ax, ay = math.min(x0, x1), math.min(y0, y1)
  local bx, by = math.max(x0, x1), math.max(y0, y1)
  if filled then
    for y = ay, by do for x = ax, bx do image.blend(img, x, y, r, g, b, a or 255) end end
  else
    for x = ax, bx do image.blend(img, x, ay, r, g, b, a or 255); image.blend(img, x, by, r, g, b, a or 255) end
    for y = ay, by do image.blend(img, ax, y, r, g, b, a or 255); image.blend(img, bx, y, r, g, b, a or 255) end
  end
end

-- Flood fill the active layer at (x,y) with tolerance.
function M.fill(doc, x, y, r, g, b, a)
  local img = M.active(doc).image
  local tr, tg, tb, ta = image.get(img, x, y)
  if tr == r and tg == g and tb == b and ta == (a or 255) then return 0 end
  local stack = {{x, y}}
  local seen, count = {}, 0
  local limit = img.w * img.h
  while #stack > 0 and count < limit do
    local p = table.remove(stack)
    local px, py = p[1], p[2]
    if px >= 0 and py >= 0 and px < img.w and py < img.h then
      local key = py * img.w + px
      if not seen[key] then
        local cr, cg, cb, ca = image.get(img, px, py)
        if math.abs(cr - tr) + math.abs(cg - tg) + math.abs(cb - tb) + math.abs(ca - ta) <= 40 then
          seen[key] = true
          image.set(img, px, py, r, g, b, a or 255)
          count = count + 1
          stack[#stack + 1] = {px + 1, py}
          stack[#stack + 1] = {px - 1, py}
          stack[#stack + 1] = {px, py + 1}
          stack[#stack + 1] = {px, py - 1}
        end
      end
    end
  end
  return count
end

-- Snapshot the active layer for undo.
function M.snapshot(doc)
  local l = M.active(doc)
  return {index = doc.active or #doc.layers, data = l.image.data}
end
function M.restore(doc, snap)
  if not snap then return false end
  local l = doc.layers[snap.index]
  if not l then return false end
  l.image.data = snap.data
  return true
end

function M.encode(doc, ext)
  ext = (ext or ''):lower()
  if ext == 'kesh' then return keshfmt.encode(doc) end
  if ext == 'png' then return png.encode(M.composite(doc)) end
  if ext == 'jpg' or ext == 'jpeg' then return jpeg.encode(M.flatten_white(doc), 85) end
  return nil, 'Kesh cannot write .' .. ext
end

function M.decode(data, ext)
  ext = (ext or ''):lower()
  if ext == 'kesh' then
    local doc, err = keshfmt.decode(data)
    if not doc then return nil, err end
    if doc.width > MAX_W or doc.height > MAX_H then
      return nil, 'Kesh document is larger than ' .. MAX_W .. 'x' .. MAX_H .. ' (the editor limit in this build)'
    end
    return doc
  elseif ext == 'png' then
    local img, err = png.decode(data)
    if not img then return nil, err end
    return M.from_image(img)
  elseif ext == 'jpg' or ext == 'jpeg' then
    local img, err = jpeg.decode(data)
    if not img then return nil, err end
    return M.from_image(img)
  elseif ext == 'svg' then
    local img, err = svg.rasterize(data)
    if not img then return nil, err end
    return M.from_image(img)
  end
  return nil, 'Kesh cannot open .' .. ext
end

function M.from_image(img)
  local doc = M.new_doc(img.w, img.h)
  if img.w > MAX_W or img.h > MAX_H then
    img = image.resize_nearest(img, math.min(img.w, MAX_W), math.min(img.h, MAX_H))
    doc.width, doc.height = img.w, img.h
  end
  doc.layers[1].image = {w = doc.width, h = doc.height, data = img.data}
  return doc
end

-- ---------------------------------------------------------------------------
-- GUI
-- ---------------------------------------------------------------------------
function M.build(host)
  local state = {doc = M.new_doc(64, 48), path = '/Home/Documents/Untitled.kesh',
    tool = 'brush', color = {30, 120, 220}, radius = 1, undo = {}, name = 'drawing', drag = nil}
  local doc = state.doc
  local title = ui.label{text = U.title('Kesh', state.name), style = ui.title, grow = 1}
  local dlg = U.dialog()
  local filebar, path
  filebar, path = U.filebar(function(p)
    state.path = p
    local data, err = fs.read(p)
    if not data then dlg:open('Open failed', err); return end
    local d, derr = M.decode(data, fs.ext(p))
    if not d then dlg:open('Cannot open file', derr); return end
    state.doc = d; doc = d; state.name = fs.strip_ext(p); state.undo = {}
    title.text = U.title('Kesh', state.name)
    path.text = p:gsub('%.[^.]*$', '') .. '.kesh'
    dlg:open('Opened', 'Loaded ' .. fs.basename(p) .. ' (' .. d.width .. 'x' .. d.height .. ')')
  end, state.path)
  local status = ui.label{text = 'brush  blue  1px   64x48', style = ui.mono, height = 20}

  local function update_title()
    title.text = U.title('Kesh', state.name)
    status.text = string.format('%s  %dpx  layers:%d', state.tool, state.radius, #doc.layers)
  end
  local function snapshot()
    state.undo[#state.undo + 1] = M.snapshot(doc)
    if #state.undo > 6 then table.remove(state.undo, 1) end
  end

  local function save_to(ext)
    local p = path.text:gsub('%.[^.]*$', '') .. '.' .. ext
    local ok, notice = format.pre_save(M.caps, ext)
    if not ok then dlg:open('Cannot save .' .. ext, notice); return end
    local data, err = M.encode(doc, ext)
    if not data then dlg:open('Cannot save .' .. ext, err); return end
    U.presave(dlg, M.caps, ext, fs.basename(p) .. ' (' .. #data .. ' bytes)', function()
      local written, wmsg = U.save_file(p, data)
      if not written then dlg:open('Save failed', wmsg); return end
      path.text = p
      state.name = fs.strip_ext(p)
      update_title()
      dlg:open('Saved', wmsg or (fs.basename(p) .. ' written (' .. #data .. ' bytes)'))
    end)
  end

  local mkbtn = function(text, fn, opts)
    local b = ui.button{text = text, height = 32, radius = 8}
    if opts then for k, v in pairs(opts) do b[k] = v end end
    b:on('clicked', fn)
    return b
  end

  local function set_tool(t)
    state.tool = t; update_title()
  end
  local savekesh = mkbtn('Save .kesh', function() save_to('kesh') end, {primary = true})
  local savepng = mkbtn('PNG', function() save_to('png') end)
  local savejpg = mkbtn('JPG', function() save_to('jpg') end)
  local bs = mkbtn('Brush', function() set_tool('brush') end)
  local be = mkbtn('Erase', function() set_tool('erase') end)
  local bf = mkbtn('Fill', function() set_tool('fill') end)
  local bl = mkbtn('Line', function() set_tool('line') end)
  local br = mkbtn('Rect', function() set_tool('rect') end)
  local bu = mkbtn('Undo', function()
    if M.restore(doc, table.remove(state.undo)) then update_title() else status.text = 'Nothing to undo' end
  end)
  local bc = mkbtn('Clear', function()
    snapshot()
    image.fill(M.active(doc).image, 255, 255, 255, 255)
  end)
  local bsizes = mkbtn('Size', function()
    state.radius = (state.radius % 4) + 1; update_title()
  end)
  local fileRow = ui.row{height = 34, gap = 6, savekesh, savepng, savejpg}
  local toolRow = ui.row{height = 34, gap = 6, bs, be, bf, bl, br, bu, bc, bsizes}
  local colors = {{'Blue', 30, 120, 220}, {'Red', 220, 40, 50}, {'Green', 30, 160, 80},
    {'Ink', 20, 30, 45}, {'White', 255, 255, 255}, {'Gold', 240, 180, 30}}
  local crow = {ui.label{text = 'Color', width = 52, height = 34}}
  for _, c in ipairs(colors) do
    local b = ui.button{width = 34, height = 34, radius = 8, text = '',
      bg = 0x1000000 * c[2] + 0x10000 * c[3] + 0x100 * c[4]}
    b:on('clicked', function()
      state.color = {c[2], c[3], c[4]}; status.text = c[1] .. '  ' .. state.tool .. '  ' .. state.radius .. 'px'
    end)
    crow[#crow + 1] = b
  end
  local CR, CH = 12, 8
  local canvas
  local function paint_at(px, py, first)
    local l = M.active(doc)
    if state.tool == 'brush' then
      M.dab(doc, px, py, state.radius, state.color[1], state.color[2], state.color[3], 255)
    elseif state.tool == 'erase' then
      M.dab(doc, px, py, state.radius, 0, 0, 0, 0, true)
    elseif state.tool == 'fill' then
      if first then M.fill(doc, px, py, state.color[1], state.color[2], state.color[3], 255) end
    elseif state.tool == 'line' and state.drag then
      if first then state.drag = {x0 = px, y0 = py} end
      return
    elseif state.tool == 'rect' and state.drag then
      if first then state.drag = {x0 = px, y0 = py} end
      return
    end
  end
  canvas = ui.canvas{grow = 1, bg = 'fill', radius = 12}
  canvas:on('render', function(_, theme)
    local x, y, w, h = canvas.x, canvas.y, canvas.w, canvas.h
    local cw = math.floor(math.min((w - 8) / CR, (h - 8) / CH))
    if cw < 2 then cw = 2 end
    local ox = x + math.floor((w - cw * CR) / 2)
    local oy = y + math.floor((h - cw * CH) / 2)
    local comp = M.composite(doc)
    for cy = 0, CH - 1 do
      for cx = 0, CR - 1 do
        local x0 = math.floor((cx + 0.5) * doc.width / CR)
        local y0 = math.floor((cy + 0.5) * doc.height / CH)
        local r, g, b, a = image.get(comp, x0, y0)
        -- composite on checkerboard for transparency
        local bgv = ((cx + cy) % 2 == 0) and 220 or 190
        local rr = math.floor((r * a + bgv * (255 - a)) / 255)
        local gg = math.floor((g * a + bgv * (255 - a)) / 255)
        local bb = math.floor((b * a + bgv * (255 - a)) / 255)
        local col = rr * 65536 + gg * 256 + bb
        ui.box(ox + cx * cw, oy + cy * cw, cw, cw, col, 0)
      end
    end
    ui.text(x + 12, y + 8, w - 24, 20, theme.muted, ui.mono,
      string.format('%dx%d  tool:%s', doc.width, doc.height, state.tool))
    -- draw the line/rect preview is omitted (events only, no timers)
    state._ox, state._oy, state._cw = ox - x, oy - y, cw
  end)
  canvas:on('pointer', function(_, kind, x, y)
    local ox, oy, cw = state._ox, state._oy, state._cw
    if not ox then return end
    local cx = math.floor((x - ox) / cw)
    local cy = math.floor((y - oy) / cw)
    if cx < 0 or cy < 0 or cx >= CR or cy >= CH then return end
    local px = math.min(doc.width - 1, math.max(0, math.floor((cx + 0.5) * doc.width / CR)))
    local py = math.min(doc.height - 1, math.max(0, math.floor((cy + 0.5) * doc.height / CH)))
    if kind == 3 then
      if state.tool == 'brush' then paint_at(px, py, false)
      elseif state.tool == 'erase' then paint_at(px, py, false)
      elseif state.tool == 'line' and state.drag then
        M.stroke(doc, state.drag.x0, state.drag.y0, px, py, state.radius,
          state.color[1], state.color[2], state.color[3], 255)
        state.drag.x0, state.drag.y0 = px, py
      elseif state.tool == 'rect' and state.drag then
        state.drag.x1, state.drag.y1 = px, py
      end
    elseif kind == 2 then
      snapshot()
      if state.tool == 'line' or state.tool == 'rect' then
        state.drag = {x0 = px, y0 = py, x1 = px, y1 = py}
      else
        state.drag = nil
        paint_at(px, py, true)
      end
    elseif kind == 4 then
      if state.tool == 'rect' and state.drag then
        M.rect(doc, state.drag.x0, state.drag.y0, state.drag.x1 or px, state.drag.y1 or py,
          state.color[1], state.color[2], state.color[3], 255, true)
      end
      state.drag = nil
    end
  end)
  local root = ui.column{gap = 6, grow = 1,
    ui.row{height = 34, title},
    filebar, fileRow, toolRow,
    ui.row{height = 34, gap = 6, C.unpack(crow)},
    canvas, status, dlg}
  update_title()
  return root
end

M.run = function() U.run_app(M, 'kesh') end
return M
