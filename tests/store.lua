-- Run with LuaJIT from the source root. Exercise the actual widget hit test
-- and the Store request channel without starting compilers or downloads.
local runtime,seen={},{}
for line in io.lines('vendor/ports/ports.tsv') do runtime[line:match('^%S+')]=true end
local open=io.open
function io.open(path,mode)
  if path=='/usr/lib/fix/ports.tsv' then return open('vendor/ports/ports.tsv',mode) end
  if path:match('^/Home/') then return nil end
  return open(path,mode)
end
local labels,icons,request={},0,0
function _paint(kind,x,y,w,h,color,style,text)
  if kind==2 then labels[text]=true end
  if kind==3 then
    assert(style>=0 and style<29)
    icons=icons+1
  end
end
function _measure(text) return #text*10 end
function _receive(id,path)
  request=id
  if id==30 or id==31 then
    assert(path:find('/') and not seen[path])
    seen[path]=id
    if runtime[path] then assert(id==31) end
  end
  return coroutine.yield()
end
ui=dofile('gui/ob.lua')
local task=coroutine.create(assert(loadfile('gui/store.lua')))
local function send(kind,x,y,key)
  labels,icons={},0
  local ok,err=coroutine.resume(task,kind,1088,636,x,y,key or 0,1,0,0,'')
  assert(ok,err)
end
local function click(x,y)
  send(2,x,y)
  send(4,x,y)
end
send()
send(1,0,0)
local count=0
for page=1,30 do
  for i=0,3 do
    if count==83 then break end
    local x,y=110+i%2*510,150+math.floor(i/2)*232
    local before=icons
    click(x,y)
    assert(labels.Install and labels.Close and icons==before+1 and request==0)
    send(6,0,0,1)
    assert(labels.Install)
    click(724,420)
    assert(request>0 and not labels.Install)
    count=count+1
  end
  click(1030,577)
end
local total,online=0,0
for path in pairs(runtime) do assert(seen[path]==31,path);total=total+1 end
for path,id in pairs(seen) do if id==30 then online=online+1 end end
for _,path in ipairs({"games/nudoku","games/moon-buggy","editors/hexedit"}) do assert(seen[path]==31,path) end
assert(total==71 and online==1 and seen["devel/luma"]==31 and seen["misc/berlyxoffice"]==31)
print('PASS',count,'Store detail dialogs and install requests')
