-- fs.lua - filesystem helpers with crash-safe atomic saving.
-- OpenBerlyx stores files in the desktop tree (/Home, /Home/Documents, ...)
-- Large documents use extended storage slots.
local M = {}
M.ROOT = ''
-- The desktop tree root is always "/Home" for user documents.
M.HOME = '/Home'
M.DOCUMENTS = '/Home/Documents'
M.DOWNLOADS = '/Home/Downloads'
M.MAX_FILE = 2097151

function M.basename(p)
  return (p:gsub('/+$', ''):match('([^/]+)$')) or p
end
function M.dirname(p)
  local d = p:match('^(.*)/[^/]*$')
  if not d or d == '' then return '.' end
  return d
end
function M.ext(p)
  local b = M.basename(p)
  return (b:match('%.([^.]+)$') or ''):lower()
end
function M.strip_ext(p)
  local b = M.basename(p)
  return (b:gsub('%.[^.]+$', ''))
end
function M.join(a, b)
  if a == '' or a == '.' then return b end
  if a:sub(-1) == '/' then return a .. b end
  return a .. '/' .. b
end
function M.with_ext(p, ext)
  local d = M.dirname(p)
  local b = M.strip_ext(p) .. '.' .. ext
  return d == '.' and b or (d .. '/' .. b)
end

function M.read(path)
  if type(path) ~= 'string' or path == '' then return nil, 'No file name' end
  local f, err = io.open(path, 'rb')
  if not f then return nil, 'Cannot open ' .. path .. (err and (' (' .. tostring(err) .. ')') or '') end
  local data = f:read('*a')
  f:close()
  if not data then return nil, 'Cannot read ' .. path end
  return data
end

function M.write_atomic(path, data)
  if type(path) ~= 'string' or path == '' then return nil, 'No file name' end
  if type(data) ~= 'string' then return nil, 'Nothing to write' end
  if #data > M.MAX_FILE then return nil, 'Document exceeds the OB file limit' end
  local tmp = path .. '.tmp'
  if M.exists(tmp) then return nil, 'Temporary file already exists: ' .. tmp end
  local f, err = io.open(tmp, 'wb')
  if not f then return nil, err end
  local ok, msg = f:write(data)
  local closed, reason = f:close()
  if not ok or not closed then os.remove(tmp); return nil, msg or reason end
  local renamed, why = os.rename(tmp, path)
  if not renamed then os.remove(tmp); return nil, why end
  return true
end

function M.exists(path)
  local f = io.open(path, 'rb')
  if f then f:close(); return true end
  return false
end

-- List files in a directory (best effort, used by the built-in file picker).
function M.list(dir)
  local out = _listdir and _listdir(dir) or {}
  table.sort(out)
  return out
end
return M
