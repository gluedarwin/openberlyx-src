local u=ui
local red=u.slider{value=.37,color=0xec6567}
local green=u.slider{value=.66,color=0x65c783}
local blue=u.slider{value=.98,color=0x80aaff}
local sample=u.column{pad=28,radius=26}
local hex=u.label{style=u.title,align='center'}
local rgb=u.label{align='center'}
local code=u.entry{height=50,hint='#RRGGBB'}
local function update()
  local function value(s)return math.floor(255*s.value+.5)end
  local r,g,b=value(red),value(green),value(blue)
  sample.bg=r*65536+g*256+b
  hex.color=(r*299+g*587+b*114>144000) and 0x121318 or 0xffffff
  rgb.color=hex.color
  hex.text=string.format('#%06X',sample.bg)
  rgb.text=string.format('RGB   %d   %d   %d',r,g,b)
  code.text,code.cursor=hex.text,7
end
code:on('activate',function(_,s)
  local v=s:match('^#?(%x%x%x%x%x%x)$')
  if not v then return end
  red.value,green.value,blue.value=tonumber(v:sub(1,2),16)/255,tonumber(v:sub(3,4),16)/255,tonumber(v:sub(5,6),16)/255
  update()
end)
sample:add(hex):add(rgb)
u.run(u.column{pad=36,gap=22,configure=update,u.label{text='Color studio',style=u.title,height=48},
 u.row{gap=28,sample,u.column{pad=24,bg='panel',radius=24,
  u.label{text='Red'},red:on('changed',update),u.label{text='Green'},green:on('changed',update),
  u.label{text='Blue'},blue:on('changed',update),code}}})
