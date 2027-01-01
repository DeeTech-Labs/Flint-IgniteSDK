local name, minute, repeated
local slot = read('slot')
local remove = ru and 'Удалить' or 'Delete'
local stamp,err = read('when.' .. (slot or 0))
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
    local exists = stamp
    if exists then button(6,14,182,116,44,remove) end
    button(7,exists and 136 or 14,182,exists and 130 or 252,44,ru and 'Сохранить' or 'Save',true)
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
        value('title',err == 9 and (ru and 'Подождите 1 с' or 'Wait 1 second')
            or (ru and 'Ошибка записи' or 'Save failed'))
    end
end

local function back()
    if page ~= 'delete' then agenda()
    else edit() end
end
local function tap(i)
    if i == 0 then back()
    elseif page == 'delete' then
        if i == 1 then edit() else save(true) end
    elseif i == 1 then
        ignite.action('system','calendar.keys.' .. minute)
    elseif i == 6 then
        clear('delete',heading())
        label(3,140,99,name)
        label(4,140,130,clock(minute),muted)
        button(1,14,177,122,47,ru and 'Отмена' or 'Cancel')
        button(2,144,177,122,47,remove,true)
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
-- Core carries the four extents of the press, or -1 beyond the tap radius.
-- Both corners must stay inside the same rectangular button.
local function inside(amount)
    if amount == 0 then return true end
    return amount >= 0 and hit(x0-(amount&15),y0-((amount>>8)&15)) == held
        and hit(x0+((amount>>4)&15),y0+((amount>>12)&15)) == held
end
local function event(kind,amount,x,y,id)
    if kind == 'touch_cancel' or kind == 'suspend' or kind == 'focus_lost' then
        release()
        pointer = nil
    elseif kind == 'touch_down' and not pointer then
        pointer,held,x0,y0,moved,repeated = id,hit(x,y),x,y,false,false
        if held then
            paint(held,true)
            if page == 'edit' and held >= 2 and held <= 5 then ignite.schedule(450) end
        end
    elseif id == pointer and (kind == 'touch_move' or kind == 'touch_up') then
        local dx,dy = x-x0,y-y0
        if held and (dx*dx+dy*dy > 64 or held ~= hit(x,y) or not inside(amount)) then
            moved = true
            release()
        end
        if kind == 'touch_up' then
            local i = held
            pointer = nil
            release()
            if i and not moved and not repeated then tap(i) end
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

if slot and selected and (err == 7 or stamp and stamp//10000 == selected) then
    name = read('draft') or (stamp and read('name.' .. slot))
    if not stamp and not name then name = ru and 'Событие' or 'Event' end
    minute = read('minute') or (stamp and (stamp//100%100*60+stamp%100) or 540)
end
if name then edit() else clear('error',readError) end
return {event=event,update=update}
