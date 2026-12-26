-- tests/khoon_test.lua - Khoon headless self-test.
return function(ok, eq)
  local khoon = require('apps.khoon')
  local wav = require('wav')
  local mp3 = require('mp3')
  local khon = require('khon')
  local format = require('format')

  local proj = khoon.new_project()
  eq('default tempo', proj.tempo, 120)
  ok('default has notes', #proj.tracks[1].notes == 3)
  eq('pitch name 69', khoon.pitch_name(69), 'A4')

  -- Offline render
  local samples, truncated = khoon.render(proj)
  ok('render produced samples', #samples > 1000, #samples)
  ok('render is not silent', math.abs(samples[1500] or 0) > 0.001)
  ok('render within 32 KiB budget', #samples * 2 <= 32000)
  ok('render not truncated for short project', truncated == false)

  -- WAV export and re-import
  local wdata, terr = khoon.encode(proj, 'wav')
  ok('wav export', wdata ~= nil, terr)
  local wi, werr = wav.decode(wdata)
  ok('wav decode', wi ~= nil, werr)
  eq('wav rate', wi.rate, 8000)
  eq('wav channels', wi.channels, 1)
  eq('wav bits', wi.bits, 16)
  ok('wav length matches render', wi.count == #samples, wi.count .. ' vs ' .. #samples)
  local imported = khoon.decode(wdata, 'wav')
  ok('wav import creates audio track', imported ~= nil and imported.tracks[1].kind == 'audio')

  -- Native project roundtrip
  local kdata, kerr = khoon.encode(proj, 'khon')
  ok('khon export', kdata ~= nil and kdata:sub(1, 5) == 'KHON1', kerr)
  local kb, kberr = khoon.decode(kdata, 'khon')
  ok('khon decode', kb ~= nil, kberr)
  eq('khon tempo', kb.tempo, 120)
  eq('khon notes', #kb.tracks[1].notes, 3)
  eq('khon note pitch', kb.tracks[1].notes[2].pitch, 72)

  -- MP3: honest refusal, never an invalid file
  local e, emsg = khoon.encode(proj, 'mp3')
  ok('mp3 export refused', e == nil and emsg ~= nil)
  ok('mp3 refusal names limitation', emsg:find('MP3') ~= nil and emsg:find('not supported') ~= nil, emsg)
  local d, dmsg = khoon.decode('ID3' .. string.rep('\0', 20), 'mp3')
  ok('mp3 decode refused', d == nil and dmsg ~= nil and dmsg:find('not supported') ~= nil)
  ok('mp3 module warns never writes', format.find(khoon.caps, 'mp3').write == 'no')

  -- MP3 inspect on a synthetic MPEG-1 Layer III stream (128 kbps, 44.1 kHz, stereo)
  local hdr = string.char(0xFF, 0xFB, 0x90, 0x00)
  local frame = hdr .. string.rep('\0', 413)
  local stream = frame .. frame .. frame
  local info, ierr = mp3.inspect(stream)
  ok('mp3 inspect synthetic', info ~= nil, ierr)
  if info then
    eq('mp3 frames', info.frames, 3)
    eq('mp3 rate', info.rate, 44100)
    eq('mp3 channels', info.channels, 2)
    eq('mp3 layer', info.layer, 3)
    ok('mp3 duration ~3 frames', math.abs(info.duration - 3 * 1152 / 44100) < 0.0001, info.duration)
  end
  local noinfo = mp3.inspect('not an mp3 file at all')
  ok('mp3 inspect rejects garbage', noinfo == nil)

  -- WAV refusal for non-PCM
  local badwav = 'RIFF\16\0\0\0WAVEfmt \16\0\0\0\3\0\1\0\128\62\0\0\0\125\0\0\2\0\16\0data\0\0\0\0'
  local bw, bwerr = wav.decode(badwav)
  ok('non-PCM wav rejected', bw == nil and bwerr ~= nil, bwerr)

  -- Caps
  local allow, notice = format.pre_save(khoon.caps, 'khon')
  ok('khon save allowed', allow == true)
  local alloww = format.pre_save(khoon.caps, 'mp3')
  ok('mp3 save refused up front', alloww == false)
end
