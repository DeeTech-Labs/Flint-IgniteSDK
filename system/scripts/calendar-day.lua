local slots, rows = {}, {}
local free,failed
local function agenda()
    clear('day',heading())
    if failed then label(1,140,125,readError) return end
    for i=1,16 do
        local t = slots[i]
        if not t then free = free or i
        elseif t//10000 == selected then
            if #rows >= 3 then clear('day',readError) return end
            local j = #rows+1
            while j > 1 and slots[rows[j-1]] > t do rows[j] = rows[j-1] j = j-1 end
            rows[j] = i
        end
    end
    for i=1,#rows do
        local k = rows[i]
        local title = read('name.' .. k)
        if not title then clear('day',readError) return end
        local t = slots[k]
        button(i,12,48+(i-1)*43,256,39,clock(t//100%100*60+t%100) .. '   ' .. title)
    end
    if #rows == 0 then label(5,140,111,ru and 'Нет событий' or 'No events',muted) end
    if #rows < 3 and free then
        button(4,15,181,250,44,ru and '+ Событие' or '+ Add event',true)
    else
        label(4,140,210,ru and 'Нет места' or 'Full',muted)
    end
end

local function event(kind,amount,x,y,id)
    if kind == 'touch_cancel' or kind == 'suspend' or kind == 'focus_lost' then
        paint(held,false)
        held,pointer = nil,nil
    elseif kind == 'touch_down' and not pointer then
        pointer,held,x0,y0 = id,hit(x,y),x,y
        paint(held,true)
    elseif id == pointer and (kind == 'touch_move' or kind == 'touch_up') then
        local dx,dy = x-x0,y-y0
        if held and (dx*dx+dy*dy > 64 or held ~= hit(x,y)) then paint(held,false) held = nil end
        if kind == 'touch_up' then
            local i = held
            pointer,held = nil,nil
            paint(i,false)
            if i == 0 then ignite.action('launch','system.calendar/main')
            elseif i then ignite.action('system','calendar.edit.' .. (rows[i] or free)) end
        end
    end
end
if selected then
    for i=1,16 do
        local t,err = read('when.' .. i)
        if err ~= 0 and err ~= 7 then failed = true break end
        slots[i] = t
    end
    agenda()
else clear('day',readError) end
return {event=event,update=function() end}
