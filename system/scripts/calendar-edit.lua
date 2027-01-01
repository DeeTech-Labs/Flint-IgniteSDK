local name, minute, repeated
local slot = read('slot')
local captions = ru and {
    delete='Удалить', save='Сохранить', wait='Подождите 1 с', error='Ошибка записи',
    cancel='Отмена', event='Событие'
} or {
    delete='Delete', save='Save', wait='Wait 1 second', error='Save failed',
    cancel='Cancel', event='Event'
}
local stamp,err = read('when.' .. (slot or 0))
if slot and selected and (err == 7 or stamp and stamp//10000 == selected) then
    name = read('draft') or (stamp and read('name.' .. slot))
    if not stamp and not name then name = captions.event end
    minute = read('minute') or (stamp and (stamp//100%100*60+stamp%100) or 540)
end

local function agenda()
    ignite.action('launch','system.calendar/day')
end
local function edit()
    clear('edit',heading())
    button(1,12,56,256,34,name)
    for i=2,5 do
        button(i,i<4 and 10 or 224,i%2 == 0 and 92 or 136,46,39,i%2 == 0 and '+' or '–')
    end
    set(ui.time,'visible',1)
    value('b15',clock(minute))
    if stamp then button(6,14,182,116,44,captions.delete) end
    button(7,stamp and 136 or 14,182,stamp and 130 or 252,44,captions.save,true)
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
        agenda()
    else
        value('title',err == 9 and captions.wait or captions.error)
    end
end

local function tap(i)
    if page == 'delete' then
        if i == 2 then save(true) else edit() end
    elseif i == 0 then agenda()
    elseif i == 1 then
        ignite.action('system','calendar.keys.' .. minute)
    elseif i == 6 then
        clear('delete',heading())
        label(3,140,99,name)
        label(4,140,130,clock(minute),muted)
        button(1,14,177,122,47,captions.cancel)
        button(2,144,177,122,47,captions.delete,true)
    elseif i == 7 then save(false)
    else
        if i < 4 then minute = (minute+(i == 2 and 60 or -60))%1440
        else minute = minute-minute%60+(minute+(i == 4 and 1 or -1))%60 end
        value('b15',clock(minute))
    end
end
local function release()
    if held then paint(held,false) end
    held = nil
    if page == 'edit' then ignite.schedule(0) end
end
local function event(kind,amount,x,y,id)
    if kind == 'touch_cancel' or kind == 'suspend' or kind == 'focus_lost' then
        release()
        pointer = nil
    elseif kind == 'touch_down' and not pointer then
        pointer,held,x0,y0,repeated = id,hit(x,y),x,y,false
        if held then
            paint(held,true)
            if page == 'edit' and held >= 2 and held <= 5 then ignite.schedule(450) end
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
local function update()
    if page == 'edit' and held and held >= 2 and held <= 5 then
        tap(held)
        repeated = true
        ignite.schedule(120)
    end
end

if name then edit() else clear('error',readError) end
return {event=event,update=update}
