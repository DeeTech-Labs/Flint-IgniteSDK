local handle=nil
ignite.value('temperature','unavailable')
local function show_error(code)
    if code == 5 then
        ignite.value('error', 'Permission denied (5)')
    else
        ignite.value('error', 'Error: '..code)
    end
end
show_error(0)
ignite.value('drops',0)
ignite.schedule(1000)
return {
 update=function(dt)
  if dt>0 and not handle then
   local e
   handle,e=ignite.sensors.subscribe(0,1,5000)
   show_error(e)
  end
 end,
 event=function(kind)
  if kind=='press' then
   local sample,e=ignite.sensors.read(0,1,false)
   show_error(e)
  end
 end,
 sensor=function(id,sample,e,drops,finished)
  show_error(e)
  ignite.value('drops',drops)
  if e==0 then
   ignite.value('temperature',''..sample.values.temperature.x)
  else
   ignite.value('temperature','unavailable')
  end
 end
}
