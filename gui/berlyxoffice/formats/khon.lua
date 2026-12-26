-- khon.lua - native Khoon DAW project format (.khon), plain text INI-like.
-- Holds tempo, tracks (name, gain, mute, solo) and clips with notes or an
-- embedded audio sample reference. Audio is stored offline as 16-bit PCM
-- in a sidecar or as hex in the project only for very short samples.
local serialize = require('serialize')
local M = {}
M.MAGIC = 'KHON1'

-- project = {title=, tempo=, tracks = {{name=, gain=, mute=, solo=, kind='synth'|'audio', notes={{start=(beats), len=, pitch=69, vel=100}}, wav=nil|{rate=,channels=,samples={...}}}}}
function M.encode(proj)
  local obj = {
    title = proj.title or 'Untitled',
    tempo = proj.tempo or 120,
    tracks = {},
  }
  for i, t in ipairs(proj.tracks or {}) do
    local tr = {
      name = t.name or ('Track ' .. i),
      gain = t.gain or 0.8,
      mute = t.mute and true or false,
      solo = t.solo and true or false,
      kind = t.kind or 'synth',
      notes = {},
    }
    for _, n in ipairs(t.notes or {}) do
      tr.notes[#tr.notes + 1] = {start = n.start or 0, len = n.len or 0.5, pitch = n.pitch or 60, vel = n.vel or 100}
    end
    if t.wav then
      tr.rate = t.wav.rate or 44100
      tr.channels = t.wav.channels or 1
      local bytes = {}
      for _, s in ipairs(t.wav.samples or {}) do
        local v = math.floor(math.max(-1, math.min(1, s)) * 32767 + 0.5)
        if v < 0 then v = v + 65536 end
        bytes[#bytes + 1] = string.format('%04x', v)
      end
      tr.pcm = table.concat(bytes)
    end
    obj.tracks[i] = tr
  end
  return M.MAGIC .. '\n' .. serialize.json_encode(obj) .. '\n'
end

function M.decode(data)
  if type(data) ~= 'string' then return nil, 'Not a Khoon project' end
  local magic, body = data:match('^([^\n]+)\n(.*)$')
  if magic ~= M.MAGIC then return nil, 'Not a Khoon project (missing ' .. M.MAGIC .. ' header)' end
  local obj, err = serialize.json_decode(body)
  if not obj then return nil, 'Khoon project is damaged: ' .. tostring(err) end
  local proj = {title = obj.title or 'Untitled', tempo = tonumber(obj.tempo) or 120, tracks = {}}
  for i, tr in ipairs(obj.tracks or {}) do
    local t = {
      name = tr.name or ('Track ' .. i), gain = tonumber(tr.gain) or 0.8,
      mute = tr.mute == true, solo = tr.solo == true, kind = tr.kind or 'synth', notes = {},
    }
    for _, n in ipairs(tr.notes or {}) do
      t.notes[#t.notes + 1] = {start = tonumber(n.start) or 0, len = tonumber(n.len) or 0.5,
        pitch = tonumber(n.pitch) or 60, vel = tonumber(n.vel) or 100}
    end
    if tr.pcm then
      local samples = {}
      for h in (tr.pcm .. ''):gmatch('%x%x%x%x') do
        local v = tonumber(h, 16) or 0
        if v >= 32768 then v = v - 65536 end
        samples[#samples + 1] = v / 32768
      end
      t.wav = {rate = tonumber(tr.rate) or 44100, channels = tonumber(tr.channels) or 1, samples = samples}
    end
    proj.tracks[i] = t
  end
  return proj
end

function M.is_khon(s) return type(s) == 'string' and s:sub(1, 5) == M.MAGIC end
return M
