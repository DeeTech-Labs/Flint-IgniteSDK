-- Local factory editor. The schedule belongs to Core, including while this VM is gone.
local set, value = ignite.set, ignite.value
local ru = ignite.read('system.locale.read', 'language_code') == 'ru'
local days = ru and {'Пн','Вт','Ср','Чт','Пт','Сб','Вс'} or {'Mo','Tu','We','Th','Fr','Sa','Su'}
local once, sync = ru and 'Один раз' or 'Once', ru and 'Задайте время' or 'Set time first'
local slots, rows, ready, editing, minute, mask, message = {}, {}
local pointer, held, x0, y0
local armed <const>, snoozed <const> = 1 << 18, 1 << 19

local function clock(m)
    local h = m // 60
    return (h < 10 and '0' or '') .. h .. ':' .. (m % 60 < 10 and '0' or '') .. m % 60
end

local function repeatLabel(bits)
    if bits == 0 then return once end
    if bits == 127 then return ru and 'Ежедневно' or 'Every day' end
    if bits == 31 then return ru and 'Будни' or 'Weekdays' end
    local label = ''
    for i = 1,7 do
        local day = 1 << (i-1)
        if bits == 127-day then return (ru and 'Кроме ' or 'Except ') .. days[i] end
        if bits & day ~= 0 then label = label .. days[i] .. ' ' end
    end
    return label
end

-- Each reusable control has a rounded surface followed by its centered label.
local function button(i, x, y, w, h, label, active)
    local n = ui.button + (i-1)*2
    set(n, 'visible', label and 1 or 0)
    set(n+1, 'visible', label and 1 or 0)
    if not label then return end
    set(n, 'x', x)
    set(n, 'y', y)
    set(n, 'w', w)
    set(n, 'h', h)
    set(n, 'color', active and 0xfffe or 0xfffb)
    set(n+1, 'color', active and 0xfffd or 0xfffc)
    set(n+1, 'x', x + w//2)
    set(n+1, 'y', y + h//2 + 7)
    value('b' .. i, label)
end

local function list()
    editing = nil
    ready = ignite.read('system.settings.read', 'alarm.ready')
    set(ui.clock, 'visible', 0)
    local count, free = 0
    for i = 1,3 do
        slots[i] = ignite.read('system.settings.read', 'alarm.' .. (i-1))
        rows[i] = nil
        if slots[i] == 0 then free = free or i
        elseif slots[i] then
            count = count + 1
            rows[count] = i
        end
    end
    rows[count+1] = free
    for i = 1,3 do
        local bits = slots[rows[i]]
        local y = 53 + (i-1)*59
        local exists = bits and bits > 0
        local on = exists and bits & armed ~= 0
        local label = exists and clock((bits & 2047)-1) or (ru and '+ Добавить' or '+ Add')
        button(i, 12, y, exists and 172 or 256, 54, bits and label)
        if exists then
            local n = ui.button + (i-1)*2 + 1
            set(n, 'y', y+21)
            local detail = bits & snoozed ~= 0 and (ru and 'Отложен' or 'Snoozed')
                or repeatLabel((bits >> 11) & 127)
            button(i+6, 12, y+22, 172, 26, detail)
            set(n+11, 'visible', 0)
            set(n+12, 'color', 0xfff9)
        else
            button(i+6)
        end
        button(i+3, 191, y, 77, 54, exists and (on and (ru and 'Вкл' or 'On') or (ru and 'Выкл' or 'Off')), on)
    end
    for i = 10,13 do button(i) end
    value('title', message or not ready and (ru and 'Ошибка чтения' or 'Read failed')
        or ready == 0 and sync or (ru and 'Будильники' or 'Alarms'))
    ignite.schedule(1000)
end

local function edit()
    value('title', message or (mask == 0 and once or (ru and 'Повтор' or 'Repeat')))
    set(ui.clock, 'visible', 1)
    value('clock', clock(minute))
    for i = 1,4 do
        button(i, i <= 2 and 10 or 224, i%2 == 1 and 49 or 94, 46, 41, i%2 == 1 and '+' or '–')
    end
    for i = 1,7 do
        button(i+4, 12 + (i-1)*37, 140, 34, 36, days[i], mask & (1 << (i-1)) ~= 0)
    end
    local existing = slots[editing] ~= 0
    button(12, 14, 182, 116, 44, existing and (ru and 'Удалить' or 'Delete'))
    button(13, existing and 136 or 14, 182, existing and 130 or 252, 44, ru and 'Сохранить' or 'Save', true)
    ignite.schedule(0)
end

local function write(i, bits)
    local error = ignite.action('system', 'alarm.' .. (((i-1) << 20) | bits))
    if error == 0 then list() else
        message = error == 7 and sync or (ru and 'Ошибка записи' or 'Save failed')
        value('title', message)
    end
end

local function tap(i)
    message = nil
    if i == 0 then
        if editing then list() else ignite.action('role','launcher') end
    elseif not editing then
        if i <= 3 then
            editing = rows[i]
            minute = slots[editing] == 0 and 420 or (slots[editing] & 2047)-1
            mask = (slots[editing] >> 11) & 127
            edit()
        else
            local slot = rows[i-3]
            write(slot, (slots[slot] & ~snoozed) ~ armed)
        end
    elseif i == 13 then
        write(editing, armed | (mask << 11) | (minute+1))
    elseif i == 12 then
        write(editing, 0)
    else
        if i <= 2 then minute = (minute + (i == 1 and 60 or -60)) % 1440
        elseif i <= 4 then minute = minute - minute%60 + (minute + (i == 3 and 1 or -1))%60
        else
            mask = mask ~ (1 << (i-5))
            button(i, 12 + (i-5)*37, 140, 34, 36, days[i-4], mask & (1 << (i-5)) ~= 0)
        end
        value('title', mask == 0 and once or (ru and 'Повтор' or 'Repeat'))
        value('clock', clock(minute))
    end
end

local function hit(x,y)
    if x < 0 or x >= 280 or y < 0 then return end
    if y < 48 and x < 58 then return 0 end
    if not editing then
        local i = (y-53)//59 + 1
        if rows[i] and (y-53)%59 < 54 and x >= 12 and x < 268 then
            if x < 184 or slots[rows[i]] == 0 then return i end
            if x >= 191 then return i+3 end
        end
    elseif y >= 49 and y < 135 then
        if x >= 10 and x < 56 then return y < 92 and 1 or 2 end
        if x >= 224 and x < 270 then return y < 92 and 3 or 4 end
    elseif y >= 140 and y < 176 and x >= 12 and x < 268 then
        return 5 + (x-12)//37
    elseif y >= 182 and y < 226 and x >= 14 and x < 266 then
        if slots[editing] == 0 or x >= 136 then return 13 end
        if x < 130 then return 12 end
    end
end

local function release()
    if held then
        if held == 0 then set(ui.back, 'color', 0xfffb)
        else
            local on = editing and (held == 13 or held >= 5 and held <= 11 and mask & (1 << (held-5)) ~= 0)
                or not editing and held > 3 and slots[rows[held-3]] & armed ~= 0
            local n = ui.button + (held-1)*2
            set(n, 'color', on and 0xfffe or 0xfffb)
            set(n+1, 'color', on and 0xfffd or 0xfffc)
        end
    end
    held = nil
end

local function event(kind, amount, x, y, id)
    if kind == 'touch_cancel' or kind == 'suspend' or kind == 'focus_lost' then
        release()
        pointer = nil
    elseif kind == 'touch_down' and not pointer then
        pointer, held, x0, y0 = id, hit(x,y), x, y
        if held then
            local n = held == 0 and ui.back or ui.button+(held-1)*2
            set(n, 'color', 0xfffa)
            if held ~= 0 then set(n+1, 'color', 0xfffc) end
        end
    elseif pointer == id and (kind == 'touch_move' or kind == 'touch_up') then
        local dx, dy = x-x0, y-y0
        if held and (dx*dx+dy*dy > 64 or held ~= hit(x,y)) then release() end
        if kind == 'touch_up' then
            local i = held
            release()
            pointer = nil
            if i then tap(i) end
        end
    end
end

local function update()
    if editing or pointer then return end
    if ready ~= ignite.read('system.settings.read', 'alarm.ready') then list() return end
    for i = 1,3 do
        if slots[i] ~= ignite.read('system.settings.read', 'alarm.' .. (i-1)) then list() return end
    end
end
list()
return {update=update, event=event}
