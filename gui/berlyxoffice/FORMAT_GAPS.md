# Format gaps and limitations

Honest list of what each file format implementation does and does not do. The same information is shown in the capability dialog before each save (see `common/format.lua` and the `caps` tables in each app module).

## Shared container layer

- **deflate/inflate:** stored, fixed Huffman and dynamic Huffman blocks. No preset dictionary; no ZIP64.
- **ZIP:** store and deflate, no encryption, no data descriptors, no ZIP64. Cross-checked against Python's `zipfile` and zlib.
- **XML:** tolerant tokeniser/DOM, CDATA, comments, entities (`&amp;`, numeric). No DTD validation, no namespaces resolution beyond local names.
- **JSON:** our own JSON-like serialiser; `\u` escapes decode to `?` above ASCII.

## Kesh formats

- **`.kesh` (native):** layers, names, visibility, opacity, blend name (only `normal` blending is implemented), 32-bit CRC per layer, zlib-compressed RGBA. Editor limit 128x96 pixels.
- **`.png`:** writes 8-bit RGBA (filters 0). Reads 8-bit greyscale, RGB, indexed, grey+alpha and RGBA with filters 0-4. Rejects interlaced (Adam7), non-8-bit and 16-bit files with a message. Layers are flattened.
- **`.jpg`:** baseline sequential only. Writer: 8-bit, 4:4:4 or greyscale, quality 1-100, standard Annex K tables. Reader: baseline SOF0/SOF1, greyscale or YCbCr, sampling factors 1-4 (4:4:4, 4:2:2, 4:2:0, etc.), restart intervals. Rejects progressive (SOF2), arithmetic coded, lossless and 4-channel CMYK/YCCK files with a clear message. No EXIF orientation, no ICC colour management. Layers and transparency are dropped (flattened on white).
- **`.svg`:** import only. Rasterises `rect`, `circle`, `ellipse`, `line`, `polyline`, `polygon`, `path` (M/L/H/V/C/Q/Z), groups with translate/scale/rotate, fill/stroke/opacity, `viewBox`, and embedded PNG data URIs. Text, gradients, filters, CSS, fonts, clip paths and masks are ignored. SVG export is not provided.

## Nevis formats

- **`.md`:** headings `#`/`##`, `>` quotes, `-` bullets, indented code and fenced code blocks. Inline emphasis, links and tables stay plain text.
- **`.txt`:** plain lines; styles dropped.
- **`.docx`:** one `word/document.xml`, styles Heading1, Heading2, Quote, bullet as `• ` prefix, code in Courier New. Reads paragraphs and runs (`w:t`, `w:tab`, `w:br`), maps styles back to the six Nevis styles. No tables, images, header/footer, comments, track changes, page setup or character formatting.
- **`.pdf`:** writer produces PDF 1.4 with Helvetica (regular/bold) and Courier, page tree, content streams, rules and boxes; JPEG images can be embedded in the model (DCTDecode) but no app creates image items yet. Text is ASCII only; other characters are written as `?`. Reader extracts page sizes and text strings from FlateDecode or uncompressed content streams; it does not render layout, images or vector graphics, and encrypted PDFs are not supported. The exported PDF has not been opened in Adobe Reader here; it validated with `file` and our own reader.

## Bechin formats

- **`.csv`:** RFC 4180 quoting (quotes doubled, fields with comma/quote/newline quoted). No delimiter options.
- **`.xlsx`:** writes one worksheet with inline strings and numbers; includes workbook, relationships and content types. Reads the first worksheet, shared strings, inline strings, numbers, booleans and formula cached values. Formulas are not evaluated or written; styles, merged cells, charts, dates (shown as serial numbers), extra sheets and column widths are dropped.

## Neshoon formats

- **`.pptx`:** each slide has a title placeholder and a body text placeholder. Includes a minimal presentation, slide master, layout and theme. No images, shapes, notes, tables, charts, transitions or animations. Opening in Microsoft PowerPoint was not tested; a repair prompt is possible.
- **`.mp4`:** ISO BMFF with `ftyp`/`mdat`/`moov`, one video track, Photo-JPEG (`mjpg`) sample entry. **Not H.264.** Each frame is a baseline JPEG of a rendered slide (320x180, 5x7 bitmap font); one frame per slide at 1 fps; no audio. Validated with ffmpeg (reads as `mjpeg` 12 fps in the format self-test, 1 fps in Neshoon export). The reader understands our MJPEG MP4 only and rejects other codecs with a message; metadata and non-fragment files only (no `moof` fragmented MP4).

## Khoon formats

- **`.khon` (native):** text project file `KHON1` + JSON-like data: tempo, tracks, synth notes (start, len in beats, MIDI pitch, velocity), optional short PCM clip as hex. Audio clips longer than the available space exceed the OB file limit.
- **`.wav`:** writes 16-bit PCM mono; reads 8-bit or 16-bit PCM, mono or stereo (mixed to mono). Non-PCM (ADPCM, float, MP3-in-WAV), 24/32-bit and extensible format are rejected. Export renders at 8000 Hz and stops at approximately 131 seconds (2 MiB file cap); this is a large quality and length limit.
- **`.mp3`:** **no encoder and no decoder.** Writing MP3 always fails with a dialog message; reading MP3 to samples always fails with a message. An existing MP3 file can be inspected: ID3v2 tag text and MPEG frame headers (duration, bitrate, sample rate, channels, layer) are parsed. MP3 is never written, so no invalid MP3 file can be produced.

## Not implemented anywhere

- Fonts other than the built-in 5x7 bitmap alphabet (video frames only).
- Encryption, digital signatures, macros.
- Non-ASCII text in PDF and uppercase-only text in rendered video frames.
