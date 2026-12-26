-- tests/neshoon_test.lua - Neshoon headless self-test.
return function(ok, eq)
  local neshoon = require('apps.neshoon')
  local pptx = require('pptx')
  local mp4 = require('mp4')
  local jpeg = require('jpeg')
  local image = require('image')
  local font = require('font')
  local format = require('format')

  local deck = {title = 'Demo', slides = {
    {title = 'Welcome to BerlyxOffice', lines = {'Nevis Bechin Neshoon Khoon Kesh', 'Second body line'}},
    {title = 'Second Slide', lines = {'Only one line'}},
  }}
  eq('slide lines default', #neshoon.slide_lines({title = 'x'}), 1)

  -- Bitmap font
  eq('font text width', font.text_width('AB', 2), 24)
  local img = neshoon.render_slide(deck.slides[1], 160, 90)
  eq('slide render width', img.w, 160)
  eq('slide render height', img.h, 90)
  -- background differs from a drawn glyph pixel
  local br, bg, bb = image.get(img, 0, 20)
  ok('slide background is dark blue', br < 60 and bb > 40, br .. ',' .. bg .. ',' .. bb)
  local found = false
  for y = 14, 34 do
    for x = 12, 150 do
      local r = image.get(img, x, y)
      if r > 200 then found = true end
    end
  end
  ok('title text pixels drawn', found)

  -- PPTX roundtrip
  local px, perr = neshoon.encode(deck, 'pptx')
  ok('pptx encode', px ~= nil, perr)
  local pd, pderr = neshoon.decode(px, 'pptx')
  ok('pptx decode', pd ~= nil, pderr)
  eq('pptx slide count', #pd.slides, 2)
  eq('pptx slide title', pd.slides[1].title, 'Welcome to BerlyxOffice')
  eq('pptx body line', pd.slides[2].lines[1], 'Only one line')

  -- MP4 slideshow export (MJPEG, not H.264)
  local mv, merr = neshoon.encode(deck, 'mp4')
  ok('mp4 encode', mv ~= nil, merr)
  local mvd, mverr = mp4.decode(mv)
  ok('mp4 decode', mvd ~= nil, mverr)
  eq('mp4 frame count', #mvd.frames, 2)
  eq('mp4 codec', mvd.codec, 'mjpg')
  eq('mp4 width', mvd.width, 320)
  eq('mp4 height', mvd.height, 180)
  local frame = jpeg.decode(mvd.frames[1])
  ok('mp4 frame is a valid JPEG', frame ~= nil and frame.w == 320 and frame.h == 180)
  local mvback = neshoon.decode(mv, 'mp4')
  ok('neshoon reads own mp4', mvback ~= nil and mvback.frames == 2)
  local caps = format.find(neshoon.caps, 'mp4')
  ok('mp4 caps say NOT H.264', caps.note:find('NOT H%.264') ~= nil, caps.note)
  local allow, notice = format.pre_save(neshoon.caps, 'mp4')
  ok('mp4 save warns', allow and notice and notice:find('H%.264') ~= nil, notice)

  -- Rejections
  local bad = neshoon.decode('garbage', 'pptx')
  ok('bad pptx rejected', bad == nil)
  local badmp4 = neshoon.decode('garbage', 'mp4')
  ok('bad mp4 rejected', badmp4 == nil)
end
