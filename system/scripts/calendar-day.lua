local rows = {}
local free,failed
local function refresh()
    if failed or not selected then return end
    twelve = setting('hour_format') == '12'
    value('title',heading())
    for i=1,#rows do
        local row = rows[i]
        value('b' .. i,clock(row.minute) .. '   ' .. row.title)
    end
end
local function agenda()
    for i=ui.box,ui.label+4 do set(i,'visible',0) end
    if failed or not selected then return end
    for i=1,16 do
        local t,err = read('when.' .. i)
        if err ~= 0 and err ~= 7 then failed = true return end
        if not t then free = free or i
        elseif t//10000 == selected then
            if #rows >= 3 then failed = true return end
            local title = read('name.' .. i)
            if not title then failed = true return end
            local minute = t//100%100*60+t%100
            local j = #rows+1
            while j > 1 and rows[j-1].minute > minute do rows[j] = rows[j-1] j = j-1 end
            rows[j] = {slot=i,minute=minute,title=title}
        end
    end
    for i=1,#rows do
        set(ui.box+i-1,'visible',1)
        set(ui.label+i-1,'visible',1)
    end
    if #rows == 0 then
        set(ui.label+4,'visible',1)
        value('b5',ru and 'Нет событий' or 'No events')
    end
    set(ui.label+3,'visible',1)
    if #rows < 3 and free then
        set(ui.box+3,'visible',1)
        value('b4',ru and '+ Событие' or '+ Add event')
    else
        set(ui.label+3,'color',muted)
        value('b4',ru and 'Нет места' or 'Full')
    end
end

local function hit(x,y)
    if x>=0 and x<58 and y>=0 and y<56 then return 0 end
    if failed or not selected then return end
    if x>=12 and x<268 and y>=56 and (y-56)%41<37 then
        local i = 1+(y-56)//41
        if rows[i] then return i end
    end
    if free and #rows<3 and x>=15 and x<265 and y>=181 and y<225 then return 4 end
end
local function paint(i,down)
    if i==0 then set(ui.back,'color',down and pressed or surface)
    elseif i then
        set(ui.box+i-1,'color',down and pressed or i==4 and accent or surface)
        if i==4 then set(ui.label+3,'color',down and text or bg) end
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
            elseif i then ignite.action('system','calendar.edit.' .. (rows[i] and rows[i].slot or free)) end
        end
    end
end
agenda()
if failed or not selected then
    for i=ui.box,ui.label+4 do set(i,'visible',0) end
    value('title',ru and 'Ошибка чтения' or 'Read failed')
end
ignite.schedule(0)
return {event=event,update=refresh}
