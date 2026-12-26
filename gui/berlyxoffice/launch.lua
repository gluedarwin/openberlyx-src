-- The manager has its own window. The kernel owns editor lifetimes.
local u=ui
local apps={
  {'Kesh','Drawing',21}, {'Khoon','Music sequencer',24},
  {'Chin','Spreadsheet',25}, {'Nevis','Word processor',12},
  {'Neshoon','Presentations',27}, {'Vizi','Web design',15}
}
local counter=u.label{color='muted',width=210}
local root=u.column{pad=24,gap=10,
  u.row{height=54,u.label{text='Applications',style=u.title},counter}}
for i,app in ipairs(apps) do
  local function request(base) return function()u.request(base+i-1)end end
  app.state=u.label{width=108,color='muted'}
  app.open=u.button{width=154,primary=true,clicked=request(50)}
  app.action=u.button{width=110,clicked=function()
    if app.running then request(56)() else request(62)() end
  end}
  root:add(u.row{bg='panel',radius=16,pad=12,gap=12,
    u.icon{id=app[3],width=48},
    u.label{text=app[1],style=u.bold,width=125},
    u.label{text=app[2],color='muted'},app.state,app.open,app.action})
end
root:on('configure',function()
  local n=0
  for i,a in ipairs(apps) do
    local installed=math.floor(u.mask/2^(i-1))%2==1
    a.running=math.floor(u.mask/2^(i+5))%2==1
    if a.running then n=n+1 end
    a.state.text=a.running and 'Running' or installed and 'Installed' or 'Available'
    a.open.text=a.running and 'Focus' or installed and 'Open' or 'Install & open'
    a.action.text=a.running and 'Close' or 'Remove'
    a.action.disabled=not installed and not a.running
  end
  counter.text=n..' of 6 running'
end)
u.run(root)
