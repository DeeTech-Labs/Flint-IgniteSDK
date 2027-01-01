-- Three tracks share the twelve o'clock origin. A quarter-wave lookup and
-- linear interpolation keep the hour marker between five-minute divisions.
local sine = {0,105,208,309,407,500,588,669,743,809,866,914,951,978,995,1000}
local function axis(step)
    step = step%720
    local sign = step < 360 and 1 or -1
    step = step%360
    if step > 180 then step = 360-step end
    local i,t = step//12+1,step%12
    if t == 0 then return sign*sine[i] end
    return sign*((12-t)*sine[i]+t*sine[i+1])//12
end

local set = ignite.set
local function marker(node,step,radius,half)
    local x = 140-half+(radius*axis(step)+500)//1000
    local y = 120-half+(radius*axis(step-180)+500)//1000
    set(node,'x',x-2)
    set(node,'y',y-2)
    set(node+1,'x',x)
    set(node+1,'y',y)
end

local ready, last
local function update()
    local utc = ignite.read('time.read')
    local offset = ignite.read('system.settings.read','utc_offset_minutes')
    local valid = utc ~= nil and offset ~= nil
    if ready ~= valid then
        for i=ui.dial,ui.second+1 do set(i,'visible',valid and 1 or 0) end
        ready,last = valid,nil
    end
    if not valid then return end
    local minute = (utc//60+offset)%720
    if minute ~= last then
        marker(ui.hour,minute,89,6)
        marker(ui.minute,minute%60*12,100,4)
        last = minute
    end
    marker(ui.second,utc%60*12,110,2)
end

ignite.schedule(1000)
return {update=update}
