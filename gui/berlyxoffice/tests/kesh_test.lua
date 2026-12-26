-- tests/kesh_test.lua - Kesh headless self-test.
return function(ok, eq)
  local image = require('image')
  local kesh = require('apps.kesh')
  local png = require('png')
  local jpeg = require('jpeg')
  local svg = require('svg')
  local format = require('format')

  local doc = kesh.new_doc(24, 16)
  eq('new doc size', doc.width .. 'x' .. doc.height, '24x16')
  eq('one background layer', #doc.layers, 1)

  kesh.dab(doc, 5, 5, 1, 200, 10, 20, 255)
  local r, g, b = image.get(doc.layers[1].image, 5, 5)
  eq('brush pixel red', r, 200)
  eq('brush pixel green', g, 10)

  local snap = kesh.snapshot(doc)
  kesh.rect(doc, 10, 2, 18, 8, 0, 0, 255, 255, true)
  local r2 = image.get(doc.layers[1].image, 12, 4)
  eq('rect fill blue', r2, 0)
  ok('undo restores pixels', kesh.restore(doc, snap) and image.get(doc.layers[1].image, 12, 4) == 255)

  kesh.fill(doc, 0, 0, 10, 200, 10, 255)
  local fr = image.get(doc.layers[1].image, 1, 1)
  eq('flood fill red', fr, 10)
  ok('flood fill stopped at brush', image.get(doc.layers[1].image, 5, 5) == 200)

  kesh.stroke(doc, 0, 15, 23, 15, 1, 5, 5, 5, 255)
  eq('line drawn', image.get(doc.layers[1].image, 12, 15), 5)

  -- layers
  local layer2 = image.new(24, 16, 0, 255, 0, 128)
  doc.layers[2] = {name = 'Green', visible = true, opacity = 1, blend = 'normal', image = layer2}
  doc.active = 2
  local keshData = kesh.encode(doc, 'kesh')
  ok('kesh encode', keshData ~= nil and #keshData > 20)
  local doc2, err = kesh.decode(keshData, 'kesh')
  ok('kesh decode', doc2 ~= nil, err)
  eq('kesh layer count', #doc2.layers, 2)
  eq('kesh layer name', doc2.layers[2].name, 'Green')

  -- PNG roundtrip with transparency
  local comp = kesh.composite(doc)
  local pngData, perr = kesh.encode(doc, 'png')
  ok('png encode', pngData ~= nil, perr)
  local pdoc, pderr = kesh.decode(pngData, 'png')
  ok('png decode', pdoc ~= nil, pderr)
  eq('png size', pdoc.width .. 'x' .. pdoc.height, '24x16')
  local pr, pg, pb = image.get(pdoc.layers[1].image, 5, 5)
  local cr, cg, cb = image.get(comp, 5, 5)
  ok('png keeps composited pixel', pr == cr and pg == cg and pb == cb, pr .. ',' .. pg .. ',' .. pb)

  -- JPEG roundtrip (4:4:4 baseline, lossy so allow error)
  local jpgData, jerr = kesh.encode(doc, 'jpg')
  ok('jpg encode', jpgData ~= nil, jerr)
  local jdoc, jderr = kesh.decode(jpgData, 'jpg')
  ok('jpg decode', jdoc ~= nil, jderr)
  eq('jpg size', jdoc.width .. 'x' .. jdoc.height, '24x16')
  local jr, jg, jb = image.get(jdoc.layers[1].image, 5, 5)
  local flat = kesh.flatten_white(doc)
  local fr0, fg0, fb0 = image.get(flat, 5, 5)
  ok('jpg approx keeps composited pixel', math.abs(jr - fr0) < 40 and math.abs(jg - fg0) < 40 and math.abs(jb - fb0) < 40,
    jr .. ',' .. jg .. ',' .. jb .. ' vs ' .. fr0 .. ',' .. fg0 .. ',' .. fb0)

  -- SVG import
  local svgdoc = '<svg xmlns="http://www.w3.org/2000/svg" width="20" height="10" viewBox="0 0 20 10"><rect x="0" y="0" width="10" height="10" fill="#ff0000"/><rect x="10" y="0" width="10" height="10" fill="#0000ff"/></svg>'
  local sdoc, serr = kesh.decode(svgdoc, 'svg')
  ok('svg rasterise', sdoc ~= nil, serr)
  if sdoc then
    local sr = image.get(sdoc.layers[1].image, 2, 2)
    local sb = image.get(sdoc.layers[1].image, 15, 2)
    ok('svg red half', sr > 200 and sb < 60, sr .. ',' .. sb)
  end

  -- rejections with clear messages
  local bad, berr = kesh.decode('not an image', 'png')
  ok('bad png rejected', bad == nil and berr ~= nil)
  local prog, progerr = jpeg.decode('\255\216\255\194\0\11\8\0\8\0\8\1\1\17\0\255\217')
  ok('progressive jpeg rejected', prog == nil and progerr ~= nil and progerr:find('Progressive') ~= nil, progerr)
  local interlaced = png.decode('\137PNG\r\n\26\n' .. string.rep('\0', 16))
  ok('truncated png rejected', interlaced == nil)

  -- capability reporting before save
  local allow, notice = format.pre_save(kesh.caps, 'jpg')
  ok('jpg save allowed with notice', allow == true and notice and notice:find('transparency') ~= nil, notice)
  local no = format.pre_save(kesh.caps, 'svg')
  ok('svg write refused', no == false)
  local cap = format.find(kesh.caps, 'png')
  ok('png caps mention interlace', cap.note:lower():find('interlac') ~= nil)
end
