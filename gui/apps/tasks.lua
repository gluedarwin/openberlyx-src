local u=ui
local path='/Home/Documents/Tasks.md'
local tasks={}
local protected=false
local input=u.entry{hint='What needs doing?',limit=90}
local status=u.label{color='muted',height=26}
local meter=u.progress{height=20}
local tree=u.column{pad=34,gap=12}
local f=io.open(path,'r')
if f then
  for line in f:lines() do
    local done,text=line:match('^%- %[(.)%] (.+)$')
    if text and (done==' ' or done=='x') then tasks[#tasks+1]={text=text,done=done=='x'}
    else protected=true end
  end
  f:close()
end
local offset=0
local rows={}
local function update(save)
  local completed=0
  for _,task in ipairs(tasks) do if task.done then completed=completed+1 end end
  meter.value=completed/math.max(1,#tasks)
  status.text=string.format('%d of %d completed    /    Documents/Tasks.md',completed,#tasks)
  if protected then
    status.text='Read only. Tasks.md also contains other text.'
    input.disabled=true
  elseif save then
    local out=io.open(path,'w')
    if not out then status.text='Cannot save Tasks.md'
    else
      for _,t in ipairs(tasks) do out:write(t.done and '- [x] ' or '- [ ] ',t.text,'\n') end
      if not out:close() then status.text='Save failed' end
    end
  end
  offset=math.max(0,math.min(offset,#tasks-5))
  for i,r in ipairs(rows) do
    local task=tasks[offset+i]
    r:show(task~=nil)
    r[1].disabled,r[2].disabled=protected,protected
    if task then r[1].text=task.text;r[1].value=task.done end
  end
  u.invalidate()
end
local function add()
  if protected or not input.text:find('%S') or #tasks>=120 then return end
  tasks[#tasks+1]={text=input.text,done=false}
  input.text,input.cursor='',0
  input:focus()
  offset=#tasks-5
  update(true)
end
tree:add(u.label{text='My tasks',style=u.title,height=48})
tree:add(status)
tree:add(meter)
tree:add(u.row{height=50,input:on('activate',add),u.button{text='Add task',primary=true,width=146,clicked=add}})
for i=1,5 do
  local t=u.toggle{changed=function(self,value) tasks[offset+i].done=value;update(true) end}
  local remove=u.button{text='Remove',width=106,clicked=function() table.remove(tasks,offset+i);update(true) end}
  rows[i]=u.row{height=53,bg='panel',radius=14,pad=5,t,remove}
  tree:add(rows[i])
end
tree:on('scroll',function(_,d)offset=offset+d;update(false)end)
tree:on('configure',function()update(false);input:focus()end)
u.run(tree)
