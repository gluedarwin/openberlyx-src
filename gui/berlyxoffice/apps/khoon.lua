-- khoon.lua - Khoon audio workstation (offline).
-- Formats: .khon (native project), .wav (read/write PCM 16-bit), .mp3
-- (inspect only; encoding and decoding are refused with a clear message).
-- OpenBerlyx exposes no audio device to LuaJIT (see PLATFORM GAPS), so
-- playback is replaced by offline rendering to WAV.
local fs = require('fs')
local U = require('ui')
local format = require('format')
local khon = require('khon')
local wav = require('wav')
local mp3 = require('mp3')

local M = {}
M.NAME = 'Khoon'
M.RATE = 8000
M.MAX_BYTES = fs.MAX_FILE - 44

M.caps = {
  {ext = 'khon', read = 'yes', write = 'yes', note = 'Native project: tempo, tracks, synth notes, short audio clips.'},
  {ext = 'wav', read = 'yes', write = 'yes',
    note = 'PCM 16-bit (8-bit accepted on read). Export renders at 8000 Hz mono and stops at the OB file limit.',
    drops = {'tempo grid (audio is flat samples)'}},
  {ext = 'mp3', read = 'partial', write = 'no',
    note = 'MP3 is never written and never decoded: BerlyxOffice has no MP3 encoder/decoder. Existing MP3 files can be inspected (duration, bitrate, tag text) only.'},
}

function M.new_project()
  return {title = 'Untitled', tempo = 120, tracks = {
    {name = 'Synth 1', kind = 'synth', gain = 0.7, mute = false, solo = false,
      notes = {{start = 0, len = 0.5, pitch = 69, vel = 100}, {start = 0.5, len = 0.5, pitch = 72, vel = 90},
        {start = 1, len = 1, pitch = 76, vel = 95}}},
  }}
end

function M.song_beats(proj)
  local last = 4
  for _, t in ipairs(proj.tracks or {}) do
    for _, n in ipairs(t.notes or {}) do
      local e = (n.start or 0) + (n.len or 0.5)
      if e > last then last = e end
    end
    if t.wav and t.wav.samples then
      local beats = #t.wav.samples / (t.rate or M.RATE) * (proj.tempo or 120) / 60
      if beats > last then last = beats end
    end
  end
  return last
end

function M.duration(proj)
  return M.song_beats(proj) * 60 / (proj.tempo or 120)
end

-- Offline synth render. Returns samples (mono, -1..1), truncated flag.
function M.render(proj)
  local rate = M.RATE
  local spb = 60 / (proj.tempo or 120)
  local seconds = M.song_beats(proj) * spb
  local maxframes = math.floor(M.MAX_BYTES / 2)
  local frames = math.min(math.floor(seconds * rate), maxframes)
  local truncated = math.floor(seconds * rate) > maxframes
  if frames < 1 then frames = 1 end
  local out = {}
  for i = 0, frames - 1 do out[i + 1] = 0 end
  local any_solo = false
  for _, t in ipairs(proj.tracks or {}) do if t.solo then any_solo = true end end
  for _, t in ipairs(proj.tracks or {}) do
    local active = not t.mute and (not any_solo or t.solo)
    if active then
      local gain = t.gain or 0.7
      for _, n in ipairs(t.notes or {}) do
        local startf = math.floor((n.start or 0) * spb * rate)
        local lenf = math.floor((n.len or 0.5) * spb * rate)
        local freq = 440 * 2 ^ (((n.pitch or 60) - 69) / 12)
        local amp = gain * ((n.vel or 100) / 127) * 0.35
        for k = 0, lenf - 1 do
          local i = startf + k
          if i >= frames then break end
          local env = 1 - k / lenf
          if k < rate * 0.005 then env = env * (k / (rate * 0.005)) end
          local v = math.sin(2 * math.pi * freq * k / rate) * amp * env
          out[i + 1] = out[i + 1] + v
        end
      end
      if t.wav and t.wav.samples then
        local wr = t.wav.rate or rate
        for k = 0, #t.wav.samples - 1 do
          local i = math.floor(k * rate / wr)
          if i >= frames then break end
          out[i + 1] = out[i + 1] + t.wav.samples[k + 1] * gain
        end
      end
    end
  end
  for i = 1, #out do
    local v = out[i]
    if v > 0.95 then v = 0.95 elseif v < -0.95 then v = -0.95 end
    out[i] = v
  end
  return out, truncated
end

function M.encode(proj, ext)
  ext = (ext or ''):lower()
  if ext == 'khon' then return khon.encode(proj) end
  if ext == 'wav' then
    local samples, truncated = M.render(proj)
    local data, err = wav.encode(samples, {rate = M.RATE, channels = 1, bits = 16})
    if not data then return nil, err end
    return data, truncated
  end
  if ext == 'mp3' then return nil, mp3.ENCODE_ERROR end
  return nil, 'Khoon cannot write .' .. ext
end

-- Returns project, or nil, err. Audio files are added as a new audio track.
function M.decode(data, ext)
  ext = (ext or ''):lower()
  if ext == 'khon' then return khon.decode(data) end
  if ext == 'wav' then
    local w, err = wav.decode(data)
    if not w then return nil, err end
    return {title = 'Imported audio', tempo = 120, tracks = {
      {name = 'Audio', kind = 'audio', gain = 0.8, mute = false, solo = false, notes = {},
        wav = {rate = w.rate, channels = w.channels, samples = w.samples}},
    }}
  end
  if ext == 'mp3' then return nil, mp3.DECODE_ERROR end
  return nil, 'Khoon cannot open .' .. ext
end

local NOTE_NAMES = {'C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'}
function M.pitch_name(p)
  p = math.floor(p or 60)
  return NOTE_NAMES[(p % 12) + 1] .. tostring(math.floor(p / 12) - 1)
end

-- ---------------------------------------------------------------------------
-- GUI
-- ---------------------------------------------------------------------------
function M.build(host)
  local state = {proj = M.new_project(), current = 1, path = '/Home/Documents/Untitled.khon', name = 'Untitled'}
  local proj = state.proj
  local title = ui.label{text = U.title('Khoon', state.name), style = ui.title, grow = 1}
  local dlg = U.dialog()
  local status = ui.label{text = '', style = ui.mono, height = 20}

  local info1 = ui.label{text = '', style = ui.bold, height = 22}
  local info2 = ui.label{text = '', style = ui.mono, height = 20}
  local info3 = ui.label{text = '', style = ui.mono, height = 20}
  local info4 = ui.label{text = '', style = ui.mono, height = 20}
  local info5 = ui.label{text = '', style = ui.mono, height = 20}
  local panel = ui.column{grow = 1, pad = 14, gap = 4, bg = 'panel', radius = 14, info1, info2, info3, info4, info5}

  local function cur()
    if state.current > #proj.tracks then state.current = #proj.tracks end
    if state.current < 1 then state.current = 1 end
    return proj.tracks[state.current]
  end

  local function refresh()
    title.text = U.title('Khoon', state.name)
    local t = cur()
    status.text = string.format('tempo %d bpm   tracks %d   length %.2f s', proj.tempo or 120, #proj.tracks, M.duration(proj))
    if t then
      info1.text = U.cut(string.format('Track %d/%d: %s (%s) gain %.2f%s%s',
        state.current, #proj.tracks, t.name, t.kind or 'synth', t.gain or 0.8,
        t.mute and ' [mute]' or '', t.solo and ' [solo]' or ''), 70)
      for i = 1, 4 do
        local n = t.notes and t.notes[i] or nil
        local label = ({info2, info3, info4, info5})[i]
        if n then
          label.text = U.cut(string.format('  beat %.2f  %s  len %.2f  vel %d',
            n.start, M.pitch_name(n.pitch), n.len, n.vel), 70)
        elseif i == 1 and t.kind == 'audio' and t.wav then
          label.text = U.cut(string.format('  audio clip: %.2f s at %d Hz', #t.wav.samples / (t.wav.rate or 8000), t.wav.rate or 8000), 70)
        else
          label.text = ''
        end
      end
    end
  end

  local filebar, path
  filebar, path = U.filebar(function(p)
    local ext = fs.ext(p)
    local data, err = fs.read(p)
    if not data then dlg:open('Open failed', err); return end
    if ext == 'mp3' then
      local info, ierr = mp3.inspect(data)
      if not info then dlg:open('MP3 inspect', ierr); return end
      path.text = p
      dlg:open('MP3 file (inspect only)',
        string.format('%d frames, %.1f s, %d Hz, %s kbps, %s ch, MPEG-%d L%d',
          info.frames or 0, info.duration or 0, info.rate or 0, math.floor((info.avg_bitrate or 0) + 0.5),
          tostring(info.channels or 0), info.version == 1 and 1 or (info.version == 2 and 2 or 2), info.layer or 0)
        .. '. ' .. mp3.DECODE_ERROR)
      return
    end
    local pnew, derr = M.decode(data, ext)
    if not pnew then dlg:open('Cannot open file', derr); return end
    if ext == 'wav' then
      -- add the imported audio as an extra track to the current project
      local t = pnew.tracks[1]
      t.name = 'Audio ' .. (#proj.tracks + 1)
      proj.tracks[#proj.tracks + 1] = t
      state.current = #proj.tracks
      state.name = fs.strip_ext(p)
      path.text = p
      refresh()
      dlg:open('WAV imported', string.format('Added audio track: %.2f s at %d Hz.', #t.wav.samples / t.wav.rate, t.wav.rate))
    else
      state.proj = pnew; proj = pnew; state.current = 1; state.name = fs.strip_ext(p); path.text = p
      refresh()
      dlg:open('Opened', fs.basename(p) .. ': ' .. #proj.tracks .. ' tracks, tempo ' .. tostring(proj.tempo))
    end
  end, state.path)

  local function save_to(ext)
    local p = path.text:gsub('%.[^.]*$', '') .. '.' .. ext
    if ext == 'mp3' then
      dlg:open('Cannot save .mp3', mp3.ENCODE_ERROR)
      return
    end
    local ok, notice = format.pre_save(M.caps, ext)
    if not ok then dlg:open('Cannot save .' .. ext, notice); return end
    local data, extra = M.encode(proj, ext)
    if not data then dlg:open('Cannot save .' .. ext, extra); return end
    local note = extra and ' (audio stopped at the OB file limit)' or ''
    U.presave(dlg, M.caps, ext, fs.basename(p) .. ' (' .. #data .. ' bytes)' .. note, function()
      local written, wmsg = U.save_file(p, data)
      if not written then dlg:open('Save failed', wmsg); return end
      path.text = p
      state.name = fs.strip_ext(p)
      refresh()
      dlg:open('Saved', wmsg or (fs.basename(p) .. ' written (' .. #data .. ' bytes)' .. note))
    end)
  end

  local function mk(text, fn, opts)
    local b = ui.button{text = text, height = 32, radius = 8}
    if opts then for k, v in pairs(opts) do b[k] = v end end
    b:on('clicked', fn)
    return b
  end

  local savekhon = mk('Save .khon', function() save_to('khon') end, {primary = true})
  local savewav = mk('Export .wav', function() save_to('wav') end)
  local savemp3 = mk('Export .mp3', function() save_to('mp3') end)
  local prevt = mk('Track <', function() state.current = state.current - 1; refresh() end)
  local nextt = mk('Track >', function() state.current = state.current + 1; refresh() end)
  local addtrack = mk('+Track', function()
    local i = #proj.tracks + 1
    proj.tracks[i] = {name = 'Synth ' .. i, kind = 'synth', gain = 0.7, mute = false, solo = false, notes = {}}
    state.current = i
    refresh()
  end)
  local addnote = mk('+Note', function()
    local t = cur()
    if not t then return end
    local last = 0
    for _, n in ipairs(t.notes or {}) do
      local e = (n.start or 0) + (n.len or 0.5)
      if e > last then last = e end
    end
    local pitches = {60, 64, 67, 69, 72, 76}
    local idx = #(t.notes or {})
    t.notes = t.notes or {}
    t.notes[#t.notes + 1] = {start = last, len = 0.5, pitch = pitches[(idx % #pitches) + 1], vel = 100}
    refresh()
  end)
  local delnote = mk('-Note', function()
    local t = cur()
    if t and t.notes and #t.notes > 0 then t.notes[#t.notes] = nil; refresh() else dlg:open('Khoon', 'This track has no notes to remove.') end
  end)

  local root = ui.column{gap = 6, grow = 1,
    ui.row{height = 34, title},
    filebar,
    ui.row{height = 34, gap = 6, savekhon, savewav, savemp3},
    ui.row{height = 34, gap = 6, prevt, nextt, addtrack, addnote, delnote},
    panel,
    status, dlg}
  refresh()
  return root
end

M.run = function() U.run_app(M, 'khoon') end
return M
