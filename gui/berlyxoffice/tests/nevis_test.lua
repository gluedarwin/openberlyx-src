-- tests/nevis_test.lua - Nevis headless self-test.
return function(ok, eq)
  local nevis = require('apps.nevis')
  local format = require('format')
  local docx = require('docx')

  local doc = {title = 'Test Note', paragraphs = {
    {text = 'Heading One', style = 'h1'},
    {text = 'Some body text with words.', style = 'normal'},
    {text = 'A quoted line', style = 'quote'},
    {text = 'A bullet item', style = 'bullet'},
    {text = 'print("code line")', style = 'code'},
    {text = 'Heading Two', style = 'h2'},
  }}
  eq('word count', nevis.word_count(doc), 2 + 5 + 3 + 3 + 2 + 2)

  -- Markdown
  local md = nevis.encode(doc, 'md')
  local mdd = nevis.decode(md, 'md')
  eq('md paragraph count', #mdd.paragraphs, #doc.paragraphs)
  eq('md h1 preserved', mdd.paragraphs[1].style, 'h1')
  eq('md h1 text', mdd.paragraphs[1].text, 'Heading One')
  eq('md quote preserved', mdd.paragraphs[3].style, 'quote')
  eq('md bullet preserved', mdd.paragraphs[4].style, 'bullet')

  -- Plain text
  local txt = nevis.encode(doc, 'txt')
  local txtd = nevis.decode(txt, 'txt')
  eq('txt paragraph count', #txtd.paragraphs, #doc.paragraphs)
  eq('txt line', txtd.paragraphs[2].text, 'Some body text with words.')

  -- DOCX
  local dx, dxerr = nevis.encode(doc, 'docx')
  ok('docx encode', dx ~= nil, dxerr)
  local db, dberr = docx.decode(dx)
  ok('docx decode', db ~= nil, dberr)
  eq('docx paragraph count', #db.paragraphs, #doc.paragraphs)
  eq('docx h1 style', db.paragraphs[1].style, 'h1')
  eq('docx body text', db.paragraphs[2].text, 'Some body text with words.')
  ok('docx bullet keeps text', db.paragraphs[4].text:find('A bullet item') ~= nil)
  eq('docx h2 style', db.paragraphs[6].style, 'h2')

  -- PDF
  local pages = nevis.paginate(doc)
  ok('pdf at least one page', #pages >= 1)
  local items = pages[1].items
  local hasText = false
  for _, it in ipairs(items) do
    if it.type == 'text' and it.text == 'Heading One' then hasText = true end
  end
  ok('pdf page has heading text item', hasText)
  local pdfData, perr = nevis.encode(doc, 'pdf')
  ok('pdf encode', pdfData ~= nil and pdfData:sub(1, 5) == '%PDF-', perr)
  local rpdf = nevis.decode(pdfData, 'pdf')
  ok('pdf decode', rpdf ~= nil)
  local all = ''
  for _, p in ipairs(rpdf and rpdf.paragraphs or {}) do all = all .. p.text .. '\n' end
  ok('pdf text extract heading', all:find('Heading One', 1, true) ~= nil)
  ok('pdf text extract body', all:find('Some body text with words.', 1, true) ~= nil)

  -- Pagination: a long document must spill onto more pages
  local long = {title = 'Long', paragraphs = {}}
  for i = 1, 80 do long.paragraphs[i] = {text = 'Line ' .. i .. ' of a fairly long document that fills pages.', style = 'normal'} end
  local lpages = nevis.paginate(long)
  ok('long document spans pages', #lpages >= 2, #lpages)

  -- Unsupported format
  local no, nerr = nevis.encode(doc, 'rtf')
  ok('unsupported export refused', no == nil and nerr ~= nil)

  -- Capability notices
  local allow, notice = format.pre_save(nevis.caps, 'txt')
  ok('txt save warns about styles', allow and notice and notice:find('styles') ~= nil)
  local allowPdf, noticePdf = format.pre_save(nevis.caps, 'pdf')
  ok('pdf save allowed', allowPdf and noticePdf and noticePdf:find('non%-ASCII') ~= nil, noticePdf)
  local bad = nevis.decode('garbage', 'docx')
  ok('bad docx rejected', bad == nil)
end
