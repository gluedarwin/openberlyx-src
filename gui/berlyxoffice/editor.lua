local u=ui
local apps={
 {'Kesh','kesh','Drawing'}, {'Khoon','khnsing','Sequence'},
 {'Chin','chin','Sheet'}, {'Nevis','nvis','Document'},
 {'Neshoon','neshoon','Presentation'}, {'Vizi','vizi','Page'}
}
local function hex(s) return (s:gsub('.',function(c)return string.format('%02x',c:byte())end)) end
local function unhex(s)
  assert(#s%2==0 and not s:find('[^0-9a-f]'))
  return (s:gsub('..',function(c)return string.char(tonumber(c,16))end))
end
local function encode(a)
  local lines={'BO1 '..a[2]}
  for k,v in pairs(a.values) do lines[#lines+1]=hex(k)..' '..hex(v) end
  return table.concat(lines,'\n')..'\n'
end
local function decode(a,raw)
  assert(raw:sub(-1)=='\n')
  local values={}
  local lines=raw:gmatch('([^\n]*)\n')
  assert(lines()=='BO1 '..a[2])
  for line in lines do
    local k,v=line:match('^(%x+) (%x*)$')
    k=unhex(k)
    assert(not values[k])
    values[k]=unhex(v)
  end
  return values
end
return function(index)
local current=assert(apps[index])
local title=u.label{style=u.title,height=52}
local file=u.entry{hint='Project name',limit=45}
local notes=u.entry{hint='Project description',limit=160}
local status=u.label{color='muted',height=34}
local function put(widget,value)widget.text=value;widget.cursor=#value end
local edit=u.entry{hint='Text',limit=240}
local back=u.button{text='Previous',width=112}
local nextField=u.button{text='Next',width=96}
local fields=u.row{height=46,back,edit,nextField}
local surface=u.canvas{grow=1}
local panel=u.column{grow=1,gap=6,fields,surface}
local function field(a)
  if a[1]=='Chin' then return string.char(65+a.index%8)..(math.floor(a.index/8)+1) end
  return 'text'
end
local function updateFields(a)
  local name=a[1]
  local grid=name=='Chin'
  fields:show(name~='Kesh' and name~='Khoon')
  back:show(grid);nextField:show(grid)
  local key=field(a)
  edit.hint=grid and key or (name=='Neshoon' and 'Slide text' or 'Text')
  local value=a.values[key] or ''
  edit.disabled=#value>240 or value:find('[%c]')~=nil
  put(edit,edit.disabled and 'Long or multiline text. Edit on desktop.' or value)
  title.text=name..'   /   '..a[3]..(grid and '    '..key or '')
end
local function refresh(msg)
  local a=current
  updateFields(a)
  put(file,a.file)
  put(notes,a.values.description or '')
  status.text=msg or ('Documents/'..a.file..'.'..a[2])
  u.invalidate()
end
local function path()
  if file.text=='' or file.text:find('[%c/\\]') or file.text:sub(1,1)=='.' then
    status.text='Enter a valid project name'
    return
  end
  return '/Home/Documents/'..file.text..'.'..current[2]
end
local function save()
  local dest=path()
  if not dest then return end
  local existing=io.open(dest,'rb')
  if existing then
    existing:close()
    if current.path~=dest then status.text='Name in use. Open it or choose another name.';return end
  end
  local tmp=dest..'.tmp'
  local f=io.open(tmp,'wb')
  if not f then status.text='Cannot create temporary file';return end
  local ok=f:write(encode(current))
  if not f:close() or not ok or not os.rename(tmp,dest) then
    os.remove(tmp);status.text='Save failed';return
  end
  current.path=dest;current.dirty=false
  refresh('Saved '..dest)
  return true
end
local function open()
  if current.dirty then status.text='Save your changes first';return end
  local src=path()
  if not src then return end
  local f=io.open(src,'rb')
  if not f then status.text='Project not found';return end
  local raw=f:read('*a');f:close()
  local ok,data=pcall(decode,current,raw)
  if not ok then status.text='Invalid project';return end
  current.values=data;current.path=src;current.undo={};current.redo={}
  refresh('Opened '..src)
end
local function change(k,v)
  local a=current
  if a.values[k]==v then return end
  table.insert(a.undo,{k,a.values[k]})
  if #a.undo>100 then table.remove(a.undo,1) end
  a.values[k]=v;a.redo={};a.dirty=true;status.text='Unsaved changes'
end
local function history(from,to)
  local a=current
  if #a[from]==0 then return end
  local record=table.remove(a[from])
  local k=record[1]
  table.insert(a[to],{k,a.values[k]})
  a.values[k]=record[2];a.dirty=true
  refresh('Unsaved changes')
end
file.changed=function(_,v)current.file=v end
notes.changed=function(_,v)change('description',v)end
edit.changed=function(_,v)change(field(current),v)end
back.clicked=function()current.index=(current.index+95)%96;refresh()end
nextField.clicked=function()current.index=(current.index+1)%96;refresh()end
local function grid(a)
  if a[1]=='Khoon' then return 16,8,'n' end
  if a[1]=='Kesh' then return 24,12,'p' end
end
local function key(prefix,x,y)
  return prefix..x..'.'..(prefix=='n' and 7-y or y)
end
surface.pointer=function(t,kind,x,y)
  local w,h,p=grid(current)
  if not w or kind~=2 or x<0 or y<0 or x>=t.w or y>=t.h then return end
  local k=key(p,math.floor(x*w/t.w),math.floor(y*h/t.h))
  change(k,current.values[k]=='1' and '0' or '1')
end
surface.render=function(t)
  local a=current
  local w,h,p=grid(a)
  if w then
    local cw,ch=t.w/w,t.h/h
    for y=0,h-1 do for x=0,w-1 do
      local on=a.values[key(p,x,y)]=='1'
      u.box(t.x+x*cw,t.y+y*ch,math.max(1,cw-2),math.max(1,ch-2),on and 'accent' or 'panel',2)
    end end
  elseif a[1]=='Chin' then
    local base=math.floor(a.index/32)*4
    for y=0,3 do for x=0,7 do
      local k=string.char(65+x)..(base+y+1)
      local px,py=t.x+x*t.w/8,t.y+y*t.h/4
      u.box(px,py,t.w/8-2,t.h/4-2,k==field(a) and 'faint' or 'panel',4)
      u.text(px+4,py,t.w/8-8,t.h/4,'ink',0,k..' '..(a.values[k] or ''))
    end end
  else
    u.box(t.x,t.y,t.w,t.h,'panel',10)
    u.text(t.x+18,t.y+10,t.w-36,36,'accent',1,a.values.description or '')
    u.text(t.x+18,t.y+52,t.w-36,36,'ink',2,a.values.text or '')
  end
end
current.index=0;current.values={};current.file='Untitled';current.undo={};current.redo={}
refresh()
local root=u.column{pad=28,gap=14,title,
 u.row{height=46,file,u.button{text='Open',width=94,clicked=open},u.button{text='Save',width=94,primary=true,clicked=save}},
 u.label{height=30,text='Project description'},u.row{height=46,notes},
 u.row{height=42,u.button{text='Undo',width=96,clicked=function()history('undo','redo')end},
 u.button{text='Redo',width=96,clicked=function()history('redo','undo')end},u.space{}},
 panel,status}
root:on('close',function()
  if not current.dirty then u.request(70);return end
  u.popup(u.column{bg='panel',pad=26,gap=16,radius=20,
    u.label{text='Save changes to '..current.file..'.'..current[2]..'?',style=u.title},
    u.label{text='Discarding removes your unsaved edits.',color='muted'},
    u.row{height=46,
      u.button{text='Cancel',clicked=function()u.popup(nil)end},
      u.button{text='Discard',clicked=function()u.request(70)end},
      u.button{text='Save',primary=true,clicked=function()
        u.popup(nil);if save() then u.request(70) end
      end}}
  })
end)
u.run(root)
end
