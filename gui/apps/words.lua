local u=ui
local path=u.entry{text='/Home/Documents/',limit=100}
local message=u.label{color='muted',height=38}
local results={}
local cards=u.row{height=200,gap=20}
for i,name in ipairs{'Words','Characters','Lines'} do
  results[i]=u.label{style=u.title,text='0',align='center'}
  cards:add(u.column{bg='panel',pad=30,radius=22,results[i],u.label{text=name,align='center',color='muted'}})
end
local function count()
  local f=io.open(path.text,'r')
  if not f then message.text='Choose a readable text file';return end
  local text=f:read(32768) or ''
  f:close()
  local _,words=text:gsub('%S+','')
  local _,chars=text:gsub('[^\128-\191]','')
  local _,lines=text:gsub('\n','')
  if #text>0 and text:sub(-1)~='\n' then lines=lines+1 end
  for i,n in ipairs{words,chars,lines} do results[i].text=tostring(n) end
  message.text=string.format('%d bytes    /    %d min read',#text,math.ceil(words/220))
end
u.run(u.column{pad=40,gap=24,u.label{text='Document statistics',height=60,style=u.title},
  u.row{height=54,path:on('activate',count),u.button{width=140,primary=true,text='Count',clicked=count}},cards,message})
