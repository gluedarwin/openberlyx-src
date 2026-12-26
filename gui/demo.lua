-- A small interactive widget example. Both this and the Store use ob.lua.
local u=ui
local title=u.label{style=u.title}
local name=u.entry{height=48}
local preview=u.label{style=u.title,align='center'}
local meter=u.progress{height=20}
local amount=u.label{width=72,style=u.bold,align='right'}
local hue=u.toggle{height=44,bg='panel',value=true}
local value=u.slider{value=.6,step=.05,bg='panel'}
local reset=u.button{width=134}
local apply=u.button{width=154,primary=true}
local function update()
  amount.text=string.format('%d%%',value.value*100+.5)
  meter.value=value.value
  meter.color=hue.value and 'accent' or 'muted'
  preview.color=meter.color
  preview.text=name.text~='' and name.text or (u.fa and 'سلام' or 'Hello, OpenBerlyx')
end
local function configure()
  name.hint=u.fa and 'متن پیش‌نمایش' or 'Preview text'
  title.text=u.fa and 'ابزارهای لواجیت' or 'LuaJIT widgets'
  hue.text=u.fa and 'رنگ سیستم' or 'Use accent color'
  reset.text=u.fa and 'بازنشانی' or 'Reset'
  apply.text=u.fa and 'ویرایش متن' or 'Edit text'
  update()
end
name:on('changed',update)
value:on('changed',update)
hue:on('changed',update)
apply:on('clicked',function() name:focus() end)
reset:on('clicked',function()
  name.text,name.cursor,hue.value,value.value='',0,true,.6
  update()
end)
u.run(u.column{pad=32,gap=24,configure=configure,
  u.row{height=48,title,reset,apply},
  u.row{gap=24,
    u.column{pad=28,gap=20,bg='panel',radius=20,name,hue,
      u.row{height=48,value,amount},u.space{}},
    u.column{pad=32,bg='panel',radius=20,preview,meter}}})
