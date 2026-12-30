-- Retained widget tree. Geometry is computed only on invalidation or resize.
local paint, wait, measure = _paint, _receive, _measure
local floor, min, max = math.floor, math.min, math.max
local ui = {normal=0, bold=1, body=2, title=3, mono=4, measure=measure}
local root, focused, pressed, action
local order, invalid = {}, true
local light = {ink=0x152436, muted=0x526581, fill=0xffffff, edge=0xd4dfed,
               panel=0xeff4fa, faint=0xe0e9f6, track=0xc6d2e0, danger=0xbd3349}
local dark = {ink=0xe8eaed, muted=0xbdc1c6, fill=0x202124, edge=0x494b51,
              panel=0x2d2e31, faint=0x40434a, track=0x57595f, danger=0xff8493}
local theme = light
local popup
function ui.popup(widget)
  popup,focused,pressed,invalid=widget,nil,nil,true
end

local Widget = {}
Widget.__index = Widget
function Widget:on(name, fn)
  self[name] = fn
  return self
end
function Widget:show(visible)
  if self.hidden ~= not visible then self.hidden = not visible; invalid = true end
  return self
end
function Widget:add(child)
  self[#self+1] = child
  invalid = true
  return child
end
function Widget:remove(child)
  for i,v in ipairs(self) do
    if v == child then table.remove(self,i); invalid=true; break end
  end
end
function Widget:focus() focused=self end
function Widget:contains(x,y)
  return x>=self.x and y>=self.y and x<self.x+self.w and y<self.y+self.h
end
function Widget:emit(name, ...)
  local fn=self[name]
  if fn then return fn(self,...) end
end
function ui.invalidate() invalid=true end
local requestText
function ui.request(id,s) action=id;requestText=s end
local function constructor(kind, input)
  return function(t)
    if type(t)=='string' then t={text=t} end
    t=t or {}
    t.kind,t.input=kind,input
    t.text=t.text or ''
    t.cursor=#t.text
    if kind=='slider' or kind=='progress' then t.value=t.value or 0 end
    return setmetatable(t,Widget)
  end
end
for _,k in ipairs{'row','column','label','progress','icon','space'} do ui[k]=constructor(k,false) end
for _,k in ipairs{'button','toggle','entry','slider','canvas'} do ui[k]=constructor(k,true) end

local function layout(t,x,y,w,h)
  t.x,t.y,t.w,t.h=x,y,w,h
  if t.input and not t.disabled then order[#order+1]=t end
  local row=t.kind=='row'
  if not row and t.kind~='column' then return end
  local pad,gap=t.pad or 0,t.gap or 10
  w,h=max(0,w-pad*2),max(0,h-pad*2)
  x,y=x+pad,y+pad
  local size=row and 'width' or 'height'
  local left,weight=(row and w or h)+gap,0
  for i=1,#t do
    local v=t[i]
    if not v.hidden then
      left=left-gap-(v[size] or 0)
      if not v[size] then weight=weight+(v.grow or 1) end
    end
  end
  for i=1,#t do
    local v=t[i]
    if not v.hidden then
      local span=v[size]
      if not span then
        local part=v.grow or 1
        span=max(0,floor(left*part/max(1,weight)))
        left,weight=left-span,weight-part
      end
      layout(v,x,y,row and span or w,row and h or span)
      if row then x=x+span+gap else y=y+span+gap end
    end
  end
end
local function arrange()
  for i=#order,1,-1 do order[i]=nil end
  layout(root,0,0,ui.width,ui.height)
  if popup then
    order={}
    local w,h=min(560,ui.width-24),min(314,ui.height-16)
    layout(popup,floor((ui.width-w)/2),floor((ui.height-h)/2),w,h)
  end
  local keep=false
  for i,v in ipairs(order) do
    v.index=i
    if v==focused then keep=true end
  end
  if not keep then focused=nil end
  invalid=false
end
local function color(c)
  return theme[c] or c
end
local function box(x,y,w,h,c,r)
  paint(1,x,y,w,h,color(c),r or 0)
end
local function text(x,y,w,h,c,style,s,align)
  if not s or #s==0 then return end
  if align then
    local offset=max(0,w-measure(s,style))
    if align=='center' then offset=floor(offset/2) elseif align~='right' then offset=0 end
    x,w=x+offset,w-offset
  end
  paint(2,x,y,w,h,color(c),style or 0,s)
end
ui.box, ui.text = box, text
local function prev(s,i)
  i=max(0,i-1)
  while i>0 and s:byte(i+1)>=128 and s:byte(i+1)<192 do i=i-1 end
  return i
end
local function following(s,i)
  i=min(#s,i+1)
  while i<#s and s:byte(i+1)>=128 and s:byte(i+1)<192 do i=i+1 end
  return i
end
local function draw(t)
  local x,y,w,h,k=t.x,t.y,t.w,t.h,t.kind
  if t.hidden or w<1 or h<1 then return end
  local active=focused==t
  local c=t.disabled and theme.muted or t.color or theme.ink
  local radius=t.radius or 12
  local mid=y+floor(h/2)
  if active and t.input then box(x-3,y-3,w+6,h+6,theme.accent,radius+3) end
  if t.bg then box(x,y,w,h,t.bg,radius) end
  if k=='row' or k=='column' then
    for i=1,#t do draw(t[i]) end
  elseif k=='label' then
    text(x,y,w,h,c,t.style,t.text,t.align)
  elseif k=='icon' then
    paint(3,x,y,w,h,0,t.id)
  elseif k=='button' then
    local main=t.primary and not t.disabled
    box(x,y,w,h,pressed==t and theme.track or t.bg or (main and theme.accent or theme.faint),radius)
    text(x+8,y,w-16,h,main and 0xffffff or c,t.style or 1,t.text,t.align or 'center')
  elseif k=='entry' then
    box(x,y,w,h,theme.edge,radius)
    box(x+1,y+1,w-2,h-2,theme.fill,radius-1)
    local s=t.text
    local start=0
    if active then
      t.cursor=min(#s,t.cursor)
      local prefix=s:sub(1,t.cursor)
      while #prefix>0 and measure(prefix,0)>w-32 do
        start=following(s,start)
        prefix=s:sub(start+1,t.cursor)
      end
      box(x+13+measure(prefix,0),mid-11,2,22,theme.accent,1)
    end
    text(x+14,y,w-28,h,#s==0 and theme.muted or c,0,#s==0 and t.hint or s:sub(start+1))
  elseif k=='toggle' then
    if active then box(x,y,w,h,t.bg or theme.fill,radius) end
    text(x+10,y,w-80,h,c,t.style,t.text)
    box(x+w-60,mid-13,48,26,t.value and theme.accent or theme.track,13)
    box(x+w-(t.value and 35 or 57),mid-10,20,20,0xffffff,10)
  elseif k=='slider' or k=='progress' then
    if active then box(x,y,w,h,t.bg or theme.fill,radius) end
    local pad=k=='slider' and 12 or 0
    local bar=floor((w-pad*2)*max(0,min(1,t.value)))
    box(x+pad,mid-4,w-2*pad,8,theme.track,4)
    if bar>0 then box(x+pad,mid-4,bar,8,t.color or theme.accent,4) end
    if pad>0 then
      box(x+bar,mid-12,24,24,theme.accent,12)
      box(x+bar+5,mid-7,14,14,theme.fill,7)
    end
  elseif k=='canvas' then t:emit('render',theme) end
end

local function hit(x,y)
  for i=#order,1,-1 do
    if order[i]:contains(x,y) then return order[i] end
  end
end
local function change(t,v)
  if t.value~=v then t.value=v; t:emit('changed',v) end
end
local function slide(t,v)
  local step=t.step or .01
  change(t,min(1,max(0,floor(v/step+.5)*step)))
end
local function pointer(kind,x,y)
  if kind==2 then
    pressed=hit(x,y)
    focused=pressed
    if pressed and pressed.kind=='entry' then
      local i=0
      while i<#pressed.text and measure(pressed.text:sub(1,following(pressed.text,i)),0)<x-9-pressed.x do
        i=following(pressed.text,i)
      end
      pressed.cursor=i
    end
  end
  local t=pressed
  if not t then return end
  t:emit('pointer',kind,x-t.x,y-t.y)
  if t.kind=='slider' then slide(t,(x-t.x-12)/max(1,t.w-24)) end
  if kind==4 then
    pressed=nil
    if t:contains(x,y) then
      if t.kind=='toggle' then change(t,not t.value) end
      t:emit('clicked')
    end
  end
end
local function keyboard(code,s)
  if popup and code==27 then ui.popup(nil);return end
  local t=focused
  if code==9 or s=='\t' then
    if #order>0 then focused=order[(t and t.index or 0)%#order+1] end
    return
  end
  if not t or t:emit('key',code,s) then return end
  if t.kind=='entry' then
    local str,i=t.text,min(#t.text,t.cursor)
    if code==256 then i=prev(str,i)
    elseif code==257 then i=following(str,i)
    elseif code==8 then
      local a=prev(str,i)
      str,i=str:sub(1,a)..str:sub(i+1),a
    elseif code==260 then str=str:sub(1,i)..str:sub(following(str,i)+1)
    elseif code==13 then t:emit('activate',str)
    elseif #s>0 and s:byte()>=32 and #str+#s<=(t.limit or 112) then
      str,i=str:sub(1,i)..s..str:sub(i+1),i+#s
    end
    t.cursor=i
    if str~=t.text then t.text=str; t:emit('changed',str) end
  elseif t.kind=='slider' and code>=256 and code<=259 then
    slide(t,t.value+((code==256 or code==259) and -1 or 1)*(t.step or .01))
  elseif code==13 or s==' ' then
    if t.kind=='toggle' then change(t,not t.value) end
    t:emit('clicked')
  end
end
function ui.run(tree)
  root=tree
  local enabled=jit.status()
  print(jit.version, enabled and 'JIT enabled' or 'interpreter')
  while true do
    local k,w,h,x,y,code,flags,mask,accent,s=wait(action or 0,requestText or '')
    requestText=nil
    action=nil
    if k==1 then
      ui.width,ui.height,ui.fa,ui.mask=w,h,flags>=2,mask
      theme=flags%2==1 and dark or light
      theme.accent=accent
      ui.theme=theme
      root:emit('configure',w,h)
      invalid=true
    elseif k>=2 and k<=4 then pointer(k,x,y)
    elseif k==5 then keyboard(code,s)
    elseif k==7 then root:emit("close")
    elseif k==6 then
      local t=hit(x,y)
      if t and t.kind=='slider' then slide(t,t.value-code*(t.step or .01))
      elseif not popup then root:emit('scroll',code) end
    end
    if invalid then arrange() end
    draw(root)
    if popup then
      box(popup.x-4,popup.y-4,popup.w+8,popup.h+8,theme.edge,28)
      draw(popup)
    end
  end
end
return ui
