local confirm = false
local name, minute, repeated, writeFailed
local slot = read('slot')
local stamp,err = read('when.' .. (slot or 0))
if slot and selected and (err == 7 or stamp and stamp//10000 == selected) then
    name = read('draft') or (stamp and read('name.' .. slot))
    if not stamp and not name then name = ru and 'Событие' or 'Event' end
    minute = read('minute') or (stamp and (stamp//100%100*60+stamp%100) or 540)
end

local function refresh()
    if not name then return end
    twelve = setting('hour_format') == '12'
    set(ui.time,'visible',not confirm and not twelve and 1 or 0)
    set(ui.time12,'visible',not confirm and twelve and 1 or 0)
    if not writeFailed then value('title',heading()) end
    value('clock',clock(minute))
end

-- The scene supplies fixed bounds for each control. Only the wide Save button changes.
local function view(deleting)
    confirm,writeFailed = deleting,false
    for i=ui.box,ui.last do
        set(i,'visible',name and ((i>=ui.cancel)==confirm) and 1 or 0)
    end
    if not name then value('title',ru and 'Ошибка чтения' or 'Read failed') return end
    refresh()
    value('name',name)
    value('delete',ru and 'Удалить' or 'Delete')
    value('cancel',ru and 'Отмена' or 'Cancel')
    value('save',ru and 'Сохранить' or 'Save')
    if not deleting and not stamp then
        set(ui.box+5,'visible',0)
        set(ui.label+5,'visible',0)
        set(ui.box+6,'x',14)
        set(ui.box+6,'w',252)
        set(ui.label+6,'x',140)
    end
end
local function hit(x,y)
    if x>=0 and x<58 and y>=0 and y<56 then return 0 end
    if not name then return end
    if confirm then
        if y>=177 and y<224 then
            if x>=14 and x<136 then return 1 end
            if x>=144 and x<266 then return 2 end
        end
    elseif y>=56 and y<90 and x>=12 and x<268 then return 1
    elseif (y>=92 and y<131 or y>=136 and y<175) then
        if x>=10 and x<56 then return y<131 and 2 or 3 end
        if x>=224 and x<270 then return y<131 and 4 or 5 end
    elseif y>=182 and y<226 then
        if stamp and x>=14 and x<130 then return 6 end
        if x>=(stamp and 136 or 14) and x<266 then return 7 end
    end
end
local function paint(i,down)
    if i==0 then set(ui.back,'color',down and pressed or surface) return end
    local on = (confirm and i==2 or i==7) and not down
    set((confirm and ui.cancel or ui.box)+i-1,'color',down and pressed or on and accent or surface)
    set((confirm and ui.cancel+2 or ui.label)+i-1,'color',on and bg or text)
end

local function save(deleting)
    local key = 'event' .. slot
    local err
    if deleting then err = ignite.storage_delete(key)
    else
        local stamp = selected*10000 + minute//60*100 + minute%60
        err = ignite.storage_set(key,stamp .. ' ' .. name)
    end
    if err == 0 then
        ignite.action('launch','system.calendar/day')
    else
        writeFailed = true
        value('title',err == 9 and (ru and 'Подождите 1 с' or 'Wait 1 second') or (ru and 'Ошибка записи' or 'Save failed'))
    end
end

local function tap(i)
    if confirm then
        if i == 2 then save(true) else view(false) end
    elseif i == 0 then ignite.action('launch','system.calendar/day')
    elseif i == 1 then
        ignite.action('system','calendar.keys.' .. minute)
    elseif i == 6 then
        view(true)
    elseif i == 7 then save(false)
    else
        if i < 4 then minute = (minute+(i == 2 and 60 or -60))%1440
        else minute = minute-minute%60+(minute+(i == 4 and 1 or -1))%60 end
        value('clock',clock(minute))
    end
end
local function release()
    if held then paint(held,false) end
    held = nil
    ignite.timer(1,0,false)
end
local function event(kind,amount,x,y,id)
    if kind == 'timer' then
        if not confirm and held and held >= 2 and held <= 5 then
            tap(held)
            repeated = true
            ignite.timer(1,120,false)
        end
    elseif kind == 'touch_cancel' or kind == 'suspend' or kind == 'focus_lost' then
        release()
        pointer = nil
    elseif kind == 'touch_down' and not pointer then
        pointer,held,x0,y0,repeated = id,hit(x,y),x,y,false
        if held then
            paint(held,true)
            if not confirm and held >= 2 and held <= 5 then ignite.timer(1,450,false) end
        end
    elseif id == pointer and (kind == 'touch_move' or kind == 'touch_up') then
        -- Core reports -1 past the tap radius. Both corners of the accumulated
        -- motion must stay inside the original button, even after a return.
        if held and (amount < 0 or held ~= hit(x,y) or
            amount > 0 and (held ~= hit(x0-(amount&15),y0-((amount>>8)&15)) or
                held ~= hit(x0+((amount>>4)&15),y0+((amount>>12)&15)))) then
            release()
        end
        if kind == 'touch_up' then
            local i = held
            pointer = nil
            release()
            if i and not repeated then tap(i) end
        end
    end
end
view(false)
ignite.schedule(0)
return {event=event,update=refresh}
