-- neshoon.lua - Neshoon presentations.
-- Formats: .pptx (title + body text per slide), .mp4 (slideshow as Photo-JPEG
-- / MJPEG frames rendered with the built-in 5x7 bitmap font; NOT H.264).
local fs = require('fs')
local U = require('ui')
local format = require('format')
local pptx = require('pptx')
local mp4 = require('mp4')
local jpeg = require('jpeg')
local image = require('image')
local font = require('font')

local M = {}
M.NAME = 'Neshoon'

M.caps = {
  {ext = 'pptx', read = 'yes', write = 'yes',
    note = 'Slide titles and body text. Includes a minimal master, layout and theme.',
    drops = {'images', 'shapes', 'speaker notes', 'theme design', 'animations'}},
  {ext = 'mp4', read = 'partial', write = 'yes',
    note = 'Slideshow video: one MJPEG (Photo-JPEG) frame per slide at 1 fps; NOT H.264. Reads our own MJPEG MP4 only.',
    drops = {'H.264/AVC, AAC audio', 'slide animation', 'editable text (frames are raster)'}},
}

function M.new_deck()
  return {title = 'Untitled', slides = {{title = 'Slide 1', lines = {''}}}}
end

function M.slide_lines(slide)
  local t = {}
  for i, l in ipairs(slide.lines or {}) do t[i] = l end
  if #t == 0 then t[1] = '' end
  return t
end

-- Render one slide to an RGBA image (16:9).
function M.render_slide(slide, w, h)
  w, h = w or 320, h or 180
  local img = image.new(w, h, 20, 32, 54, 255)
  font.fill_rect(img, 0, 0, w, 4, 79, 129, 189, 255)
  local title = tostring(slide.title or '')
  local lines = font.wrap(title, 2, w - 24)
  font.draw_text(img, 12, 14, lines[1] or '', 2, 255, 255, 255, 255)
  local y = 44
  for _, line in ipairs(slide.lines or {}) do
    for _, wl in ipairs(font.wrap(line, 1, w - 24)) do
      if y + 9 < h - 8 then font.draw_text(img, 14, y, wl, 1, 230, 236, 245, 255) end
      y = y + 12
    end
    y = y + 4
  end
  font.draw_text(img, w - 34, h - 14, tostring(slide._index or ''), 1, 150, 170, 200, 255)
  return img
end

function M.slide_frames(deck, w, h)
  local frames = {}
  for i, s in ipairs(deck.slides or {}) do
    s._index = i
    local img = M.render_slide(s, w, h)
    frames[i] = jpeg.encode(img, 72)
  end
  return frames
end

function M.encode(deck, ext)
  ext = (ext or ''):lower()
  if ext == 'pptx' then return pptx.encode(deck.slides) end
  if ext == 'mp4' then
    local frames = M.slide_frames(deck, 320, 180)
    return mp4.encode(frames, {fps = 1, width = 320, height = 180})
  end
  return nil, 'Neshoon cannot write .' .. ext
end

function M.decode(data, ext)
  ext = (ext or ''):lower()
  if ext == 'pptx' then
    local r, err = pptx.decode(data)
    if not r then return nil, err end
    return {title = 'Presentation', slides = r.slides}
  elseif ext == 'mp4' then
    local r, err = mp4.decode(data)
    if not r then return nil, err end
    if r.codec ~= 'mjpg' then
      return nil, 'MP4 uses codec "' .. tostring(r.codec) .. '"; Neshoon can only read MJPEG (Photo-JPEG) movies'
    end
    -- One slide per decoded frame; text cannot be recovered from a raster.
    local slides = {}
    for i = 1, #r.frames do slides[i] = {title = 'Frame ' .. i, lines = {'(video frame, no editable text)'}} end
    return {title = 'Movie', slides = slides, video_only = true, frames = #r.frames}
  end
  return nil, 'Neshoon cannot open .' .. ext
end

-- ---------------------------------------------------------------------------
-- GUI
-- ---------------------------------------------------------------------------
function M.build(host)
  local state = {deck = M.new_deck(), current = 1, path = '/Home/Documents/Untitled.pptx', name = 'Untitled'}
  local deck = state.deck
  local title = ui.label{text = U.title('Neshoon', state.name), style = ui.title, grow = 1}
  local dlg = U.dialog()
  local status = ui.label{text = '', style = ui.mono, height = 20}

  local ptitle = ui.label{text = '', style = ui.title, align = 'center', height = 36}
  local plines = {}
  for i = 1, 4 do plines[i] = ui.label{text = '', style = ui.body, align = 'center', height = 22} end
  local preview = ui.column{grow = 1, pad = 14, gap = 4, bg = 'panel', radius = 14, ptitle, plines[1], plines[2], plines[3], plines[4]}

  local titleEntry = ui.entry{grow = 1, height = 36, hint = 'Slide title', limit = 80}
  local bodyEntry = ui.entry{grow = 2, height = 36, hint = 'Body lines separated by |', limit = 110}

  local function update_preview()
    local s = deck.slides[state.current]
    if not s then return end
    ptitle.text = U.cut(s.title or '', 40)
    local lines = s.lines or {}
    for i = 1, 4 do
      if lines[i] and lines[i] ~= '' then plines[i].text = U.cut(lines[i], 60); plines[i]:show(true)
      else plines[i]:show(false) end
    end
    status.text = string.format('slide %d of %d', state.current, #deck.slides)
    title.text = U.title('Neshoon', state.name)
  end

  local function load_slide()
    local s = deck.slides[state.current]
    if not s then return end
    titleEntry.text = s.title or ''
    bodyEntry.text = table.concat(M.slide_lines(s), ' | ')
    update_preview()
  end

  local function pull()
    local s = deck.slides[state.current]
    if not s then return end
    s.title = titleEntry.text or ''
    local lines = {}
    for part in ((bodyEntry.text or '') .. '|'):gmatch('([^|]*)|') do
      lines[#lines + 1] = (part:gsub('^%s+', ''):gsub('%s+$', ''))
    end
    if #lines == 0 then lines[1] = '' end
    s.lines = lines
  end

  titleEntry:on('changed', function() pull(); update_preview() end)
  bodyEntry:on('changed', function() pull(); update_preview() end)

  local filebar, path
  filebar, path = U.filebar(function(p)
    local data, err = fs.read(p)
    if not data then dlg:open('Open failed', err); return end
    local d, derr = M.decode(data, fs.ext(p))
    if not d then dlg:open('Cannot open file', derr); return end
    state.deck = d; deck = d; state.current = 1; state.name = fs.strip_ext(p); path.text = p
    load_slide()
    if d.video_only then
      dlg:open('Opened movie', 'Loaded ' .. tostring(d.frames) .. ' frames as slides. Text inside video frames is not editable.')
    else
      dlg:open('Opened', fs.basename(p) .. ': ' .. #deck.slides .. ' slides')
    end
  end, state.path)

  local function save_to(ext)
    pull()
    local p = path.text:gsub('%.[^.]*$', '') .. '.' .. ext
    local ok, notice = format.pre_save(M.caps, ext)
    if not ok then dlg:open('Cannot save .' .. ext, notice); return end
    local data, err = M.encode(deck, ext)
    if not data then dlg:open('Cannot save .' .. ext, err); return end
    if #data > fs.MAX_FILE then
      dlg:open('Too large', '.' .. ext .. ' export is ' .. #data .. ' bytes; OpenBerlyx files hold at most ' .. fs.MAX_FILE
        .. ' bytes. Use fewer slides.')
      return
    end
    U.presave(dlg, M.caps, ext, fs.basename(p) .. ' (' .. #data .. ' bytes)', function()
      local written, wmsg = U.save_file(p, data)
      if not written then dlg:open('Save failed', wmsg); return end
      path.text = p
      dlg:open('Saved', wmsg or (fs.basename(p) .. ' written (' .. #data .. ' bytes)'))
    end)
  end

  local function mk(text, fn, opts)
    local b = ui.button{text = text, height = 32, radius = 8}
    if opts then for k, v in pairs(opts) do b[k] = v end end
    b:on('clicked', fn)
    return b
  end

  local savepptx = mk('Save .pptx', function() save_to('pptx') end, {primary = true})
  local savemp4 = mk('Save .mp4', function() save_to('mp4') end)
  local newb = mk('New', function()
    dlg:open('New deck', 'Clear all slides and start a new presentation?', function()
      state.deck = M.new_deck(); deck = state.deck; state.current = 1; state.name = 'Untitled'
      load_slide()
    end)
  end)
  local addb = mk('+Slide', function()
    pull()
    deck.slides[#deck.slides + 1] = {title = 'Slide ' .. (#deck.slides + 1), lines = {''}}
    state.current = #deck.slides
    load_slide()
  end)
  local delb = mk('Del', function()
    pull()
    if #deck.slides > 1 then
      table.remove(deck.slides, state.current)
      if state.current > #deck.slides then state.current = #deck.slides end
    else
      deck.slides[1] = {title = 'Slide 1', lines = {''}}
    end
    load_slide()
  end)
  local prevb = mk('<', function()
    pull()
    if state.current > 1 then state.current = state.current - 1 end
    load_slide()
  end, {width = 34})
  local nextb = mk('>', function()
    pull()
    if state.current < #deck.slides then state.current = state.current + 1 end
    load_slide()
  end, {width = 34})

  local root = ui.column{gap = 6, grow = 1,
    ui.row{height = 34, title},
    filebar,
    ui.row{height = 34, gap = 6, savepptx, savemp4, newb, addb, delb, prevb, nextb},
    preview,
    ui.row{height = 36, gap = 6, ui.label{text = 'Title', width = 52, height = 36}, titleEntry},
    ui.row{height = 36, gap = 6, ui.label{text = 'Body', width = 52, height = 36}, bodyEntry},
    status, dlg}
  load_slide()
  return root
end

M.run = function() U.run_app(M, 'neshoon') end
return M
