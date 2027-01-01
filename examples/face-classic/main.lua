-- Half-degree steps, clockwise from noon. Interpolate a quarter wave in
-- fixed point so both hands can move between the printed minute marks.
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
-- Each short antialiased stroke is symmetric through the centre. The 30
-- masks cover 60 directions. Place each segment on the exact half-degree ray.
local function hand(first,count,step,stride)
    local x,y = axis(step),axis(step-180)
    local mask = 200 + (step+6)//12%30
    for i=0,count-1 do
        local radius = 7+stride*i
        local node = first+i
        if set(node,'image',mask) ~= 0 then return false end
        set(node,'x',128+(x*radius+500)//1000)
        set(node,'y',91+(y*radius+500)//1000)
    end
    return true
end

local ready, last
local function update()
    local utc = ignite.read('time.read')
    local offset = ignite.read('system.settings.read','utc_offset_minutes')
    local valid = utc ~= nil and offset ~= nil
    if ready ~= valid then
        for i=ui.dial,ui.second do set(i,'visible',valid and 1 or 0) end
        set(ui.time,'x',valid and 72 or 140)
        set(ui.time,'y',valid and 225 or 108)
        set(ui.date,'x',valid and 181 or 140)
        set(ui.date,'y',valid and 225 or 144)
        ready,last = valid,nil
    end
    if not valid then return end
    local minute = (utc//60+offset)%720
    if last ~= minute then
        local shown = hand(ui.hour,3,minute,16) and hand(ui.minute,5,minute%60*12,15)
        for i=ui.hour,ui.pin do set(i,'visible',shown and 1 or 0) end
        set(ui.hub,'x',133)
        set(ui.hub,'y',96)
        set(ui.pin,'x',136)
        set(ui.pin,'y',99)
        last = minute
    end
    local step = utc%60*12
    set(ui.second,'x',137+(axis(step)*88+500)//1000)
    set(ui.second,'y',100+(axis(step-180)*88+500)//1000)
end

ignite.schedule(1000)
return {update=update}
