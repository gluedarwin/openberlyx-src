-- pptx.lua - PowerPoint (.pptx) reader/writer on our ZIP+XML layer.
-- Each slide gets a title and body text lines. Shapes, images, theme design
-- and animations are not written (see FORMAT GAPS). The package includes a
-- minimal master/layout/theme so Office can open it without repair where
-- possible; strict Office versions may still complain (documented).
local zip = require('zip')
local xml = require('xml')
local M = {}

local function esc(s)
  return (tostring(s):gsub('&', '&amp;'):gsub('<', '&lt;'):gsub('>', '&gt;'))
end

local NS = 'xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" '
  .. 'xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships" '
  .. 'xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main"'

local function slide_xml(slide, index)
  local title = esc(slide.title or '')
  local lines = slide.lines or {}
  local paras = {}
  if #lines == 0 then lines = {''} end
  for _, line in ipairs(lines) do
    paras[#paras + 1] = '<a:p><a:r><a:rPr lang="en-US"/><a:t>' .. esc(line) .. '</a:t></a:r></a:p>'
  end
  if title == '' then title = 'Slide ' .. index end
  return '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
    .. '<p:sld ' .. NS .. '><p:cSld><p:spTree>'
    .. '<p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr>'
    .. '<p:grpSpPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="0" cy="0"/><a:chOff x="0" y="0"/><a:chExt cx="0" cy="0"/></a:xfrm></p:grpSpPr>'
    .. '<p:sp><p:nvSpPr><p:cNvPr id="2" name="Title 1"/><p:cNvSpPr><a:spLocks noGrp="1"/></p:cNvSpPr><p:nvPr/></p:nvSpPr>'
    .. '<p:spPr><a:xfrm><a:off x="457200" y="274638"/><a:ext cx="8229600" cy="1143000"/></a:xfrm>'
    .. '<a:prstGeom prst="rect"><a:avLst/></a:prstGeom></p:spPr>'
    .. '<p:txBody><a:bodyPr/><a:lstStyle/><a:p><a:r><a:rPr lang="en-US"/><a:t>' .. title .. '</a:t></a:r></a:p></p:txBody></p:sp>'
    .. '<p:sp><p:nvSpPr><p:cNvPr id="3" name="Content Placeholder 2"/><p:cNvSpPr><a:spLocks noGrp="1"/></p:cNvSpPr><p:nvPr><p:ph idx="1"/></p:nvPr></p:nvSpPr>'
    .. '<p:spPr><a:xfrm><a:off x="457200" y="1600200"/><a:ext cx="8229600" cy="4525963"/></a:xfrm>'
    .. '<a:prstGeom prst="rect"><a:avLst/></a:prstGeom></p:spPr>'
    .. '<p:txBody><a:bodyPr/><a:lstStyle/>' .. table.concat(paras) .. '</p:txBody></p:sp>'
    .. '</p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:sld>'
end

local SLIDE_RELS = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
  .. '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
  .. '<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/slideLayout" Target="../slideLayouts/slideLayout1.xml"/>'
  .. '</Relationships>'
local LAYOUT = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
  .. '<p:sldLayout ' .. NS .. ' type="obj" preserve="1"><p:cSld name="Title and Content"><p:spTree>'
  .. '<p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr>'
  .. '<p:grpSpPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="0" cy="0"/><a:chOff x="0" y="0"/><a:chExt cx="0" cy="0"/></a:xfrm></p:grpSpPr>'
  .. '</p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:sldLayout>'
local LAYOUT_RELS = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
  .. '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
  .. '<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/slideMaster" Target="../slideMasters/slideMaster1.xml"/>'
  .. '</Relationships>'
local MASTER = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
  .. '<p:sldMaster ' .. NS .. '><p:cSld><p:spTree>'
  .. '<p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr>'
  .. '<p:grpSpPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="0" cy="0"/><a:chOff x="0" y="0"/><a:chExt cx="0" cy="0"/></a:xfrm></p:grpSpPr>'
  .. '</p:spTree></p:cSld><p:clrMap bg1="lt1" tx1="dk1" bg2="lt2" tx2="dk2" accent1="accent1" accent2="accent2" '
  .. 'accent3="accent3" accent4="accent4" accent5="accent5" accent6="accent6" hlink="hlink" folHlink="folHlink"/>'
  .. '<p:sldLayoutIdLst><p:sldLayoutId id="2147483649" r:id="rId1"/></p:sldLayoutIdLst></p:sldMaster>'
local MASTER_RELS = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
  .. '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
  .. '<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/slideLayout" Target="../slideLayouts/slideLayout1.xml"/>'
  .. '<Relationship Id="rId2" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/theme" Target="../theme/theme1.xml"/>'
  .. '</Relationships>'
local THEME = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
  .. '<a:theme xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" name="Office Theme"><a:themeElements>'
  .. '<a:clrScheme name="Office"><a:dk1><a:sysClr val="windowText" lastClr="000000"/></a:dk1>'
  .. '<a:lt1><a:sysClr val="window" lastClr="FFFFFF"/></a:lt1><a:dk2><a:srgbClr val="1F497D"/></a:dk2>'
  .. '<a:lt2><a:srgbClr val="EEECE1"/></a:lt2><a:accent1><a:srgbClr val="4F81BD"/></a:accent1>'
  .. '<a:accent2><a:srgbClr val="C0504D"/></a:accent2><a:accent3><a:srgbClr val="9BBB59"/></a:accent3>'
  .. '<a:accent4><a:srgbClr val="8064A2"/></a:accent4><a:accent5><a:srgbClr val="4BACC6"/></a:accent5>'
  .. '<a:accent6><a:srgbClr val="F79646"/></a:accent6><a:hlink><a:srgbClr val="0000FF"/></a:hlink>'
  .. '<a:folHlink><a:srgbClr val="800080"/></a:folHlink></a:clrScheme>'
  .. '<a:fontScheme name="Office"><a:majorFont><a:latin typeface="Calibri"/><a:ea typeface=""/><a:cs typeface=""/></a:majorFont>'
  .. '<a:minorFont><a:latin typeface="Calibri"/><a:ea typeface=""/><a:cs typeface=""/></a:minorFont></a:fontScheme>'
  .. '<a:fmtScheme name="Office"><a:fillStyleLst><a:solidFill><a:schemeClr val="phClr"/></a:solidFill>'
  .. '<a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:fillStyleLst>'
  .. '<a:lnStyleLst><a:ln w="9525"><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:ln>'
  .. '<a:ln w="25400"><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:ln>'
  .. '<a:ln w="38100"><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:ln></a:lnStyleLst>'
  .. '<a:effectStyleLst><a:effectStyle><a:effectLst/></a:effectStyle><a:effectStyle><a:effectLst/></a:effectStyle>'
  .. '<a:effectStyle><a:effectLst/></a:effectStyle></a:effectStyleLst>'
  .. '<a:bgFillStyleLst><a:solidFill><a:schemeClr val="phClr"/></a:solidFill>'
  .. '<a:solidFill><a:schemeClr val="phClr"/></a:solidFill><a:solidFill><a:schemeClr val="phClr"/></a:solidFill></a:bgFillStyleLst>'
  .. '</a:fmtScheme></a:themeElements></a:theme>'

-- slides = list of {title=, lines={...}}
function M.encode(slides)
  local entries = {}
  local ct = {'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n',
    '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">',
    '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>',
    '<Default Extension="xml" ContentType="application/xml"/>',
    '<Override PartName="/ppt/presentation.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml"/>',
    '<Override PartName="/ppt/slideMasters/slideMaster1.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.slideMaster+xml"/>',
    '<Override PartName="/ppt/slideLayouts/slideLayout1.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.slideLayout+xml"/>',
    '<Override PartName="/ppt/theme/theme1.xml" ContentType="application/vnd.openxmlformats-officedocument.theme+xml"/>'}
  local pres_rels = {'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n',
    '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">',
    '<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/slideMaster" Target="slideMasters/slideMaster1.xml"/>'}
  local sld_ids = {}
  local n = #slides
  for i, s in ipairs(slides) do
    local rid = 'rId' .. (i + 1)
    ct[#ct + 1] = '<Override PartName="/ppt/slides/slide' .. i
      .. '.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.slide+xml"/>'
    pres_rels[#pres_rels + 1] = '<Relationship Id="' .. rid
      .. '" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/slide" Target="slides/slide' .. i .. '.xml"/>'
    sld_ids[#sld_ids + 1] = '<p:sldId id="' .. (255 + i) .. '" r:id="' .. rid .. '"/>'
    entries[#entries + 1] = {name = 'ppt/slides/slide' .. i .. '.xml', data = slide_xml(s, i)}
    entries[#entries + 1] = {name = 'ppt/slides/_rels/slide' .. i .. '.xml.rels', data = SLIDE_RELS, store = true}
  end
  ct[#ct + 1] = '</Types>'
  pres_rels[#pres_rels + 1] = '</Relationships>'
  local presentation = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
    .. '<p:presentation ' .. NS .. ' saveSubsetFonts="1">'
    .. '<p:sldMasterIdLst><p:sldMasterId id="2147483648" r:id="rId1"/></p:sldMasterIdLst>'
    .. '<p:sldIdLst>' .. table.concat(sld_ids) .. '</p:sldIdLst>'
    .. '<p:sldSz cx="9144000" cy="6858000" type="screen4x3"/>'
    .. '<p:notesSz cx="6858000" cy="9144000"/></p:presentation>'
  local all = {
    {name = '[Content_Types].xml', data = table.concat(ct), store = true},
    {name = '_rels/.rels', data = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="ppt/presentation.xml"/></Relationships>', store = true},
    {name = 'ppt/presentation.xml', data = presentation},
    {name = 'ppt/_rels/presentation.xml.rels', data = table.concat(pres_rels), store = true},
    {name = 'ppt/slideMasters/slideMaster1.xml', data = MASTER},
    {name = 'ppt/slideMasters/_rels/slideMaster1.xml.rels', data = MASTER_RELS, store = true},
    {name = 'ppt/slideLayouts/slideLayout1.xml', data = LAYOUT},
    {name = 'ppt/slideLayouts/_rels/slideLayout1.xml.rels', data = LAYOUT_RELS, store = true},
    {name = 'ppt/theme/theme1.xml', data = THEME},
  }
  for _, e in ipairs(entries) do all[#all + 1] = e end
  return zip.build(all)
end

function M.decode(data)
  local z, err = zip.parse(data)
  if not z then return nil, 'Not a PowerPoint file: ' .. tostring(err) end
  local names = {}
  for _, name in ipairs(z.order) do
    local idx = tonumber(name:match('^ppt/slides/slide(%d+)%.xml$'))
    if idx then names[#names + 1] = {idx = idx, name = name} end
  end
  if #names == 0 then return nil, 'Presentation has no slides' end
  table.sort(names, function(a, b) return a.idx < b.idx end)
  local slides = {}
  for _, entry in ipairs(names) do
    local dom, xerr = xml.parse(z.files[entry.name].data)
    if not dom then return nil, 'Slide ' .. entry.idx .. ' XML is damaged: ' .. tostring(xerr) end
    local shapes = xml.find(dom, 'sp')
    local title, lines = '', {}
    for si, sp in ipairs(shapes) do
      local is_title = false
      for _, ph in ipairs(xml.find(sp, 'ph')) do
        local t = xml.attr(ph, 'type')
        if t == 'title' or t == 'ctrTitle' or (si == 1 and t == nil) then is_title = true end
      end
      local paras = {}
      for _, p in ipairs(xml.find(sp, 'p')) do
        local out = {}
        for _, t in ipairs(xml.find(p, 't')) do out[#out + 1] = xml.text(t) end
        paras[#paras + 1] = table.concat(out)
      end
      local joined = table.concat(paras, ' ')
      if si == 1 and not is_title then is_title = true end
      if is_title and title == '' then title = joined
      else for _, l in ipairs(paras) do if l ~= '' then lines[#lines + 1] = l end end end
    end
    slides[#slides + 1] = {title = title, lines = lines}
  end
  return {slides = slides}
end

return M
