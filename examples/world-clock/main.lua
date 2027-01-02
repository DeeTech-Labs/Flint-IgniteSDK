local set, value, read = ignite.set, ignite.value, ignite.read
local ru = read('system.locale.read','language_code') == 'ru'
local zones, keys = {}, {'zone1','zone2','zone3'}
local slot, draft, pointer, held, repeated
local surface <const>, pressed <const>, accent <const> = 0xfffb,0xfffa,0xfffe

for i=1,3 do
    local n,e = ignite.storage_get(keys[i],0)
    if e == 0 and n >= -720 and n <= 840 then zones[i] = n
    -- Missing keys can be added. Other failures lock the slot until a fresh launch.
    elseif e ~= 7 then zones[i] = false end
end

local function two(n)
    return (n < 10 and '0' or '') .. n
end

local function offset(n)
    local m = n < 0 and -n or n
    return (n < 0 and 'UTC-' or 'UTC+') .. two(m//60) .. ':' .. two(m%60)
end

local function clock(m,twelve)
    if not m then return '--:--' end
    local h = m//60%24
    if twelve then
        return (h+11)%12+1 .. ':' .. two(m%60) .. (h < 12 and ' AM' or ' PM')
    end
    return two(h) .. ':' .. two(m%60)
end

local function refresh()
    local utc = read('time.read')
    local source = read('system.settings.read','time_source')
    local home = read('system.settings.read','utc_offset_minutes')
    local twelve = read('system.settings.read','hour_format') == '12'
    local minutes = utc and utc//60
    local here = minutes and home and minutes+home
    local title = ru and 'Мировое время' or 'World Clock'
    if not here then title = ru and 'Нет времени' or 'Time not set'
    elseif source ~= 'rtc' and source ~= 'companion' and source ~= 'manual' then
        title = ru and 'Сверьте время' or 'Check time'
    end
    value('title',title)
    value('home',ru and 'Местное' or 'Local')
    value('localtime',clock(here,twelve))
    for i=1,3 do
        local n = zones[i]
        local m = minutes and n and minutes+n
        local day = m and here and m//1440-here//1440 or 0
        local label = n and offset(n) or (ru and '+ Добавить' or '+ Add')
        if n == false then label = ru and 'Сбой чтения' or 'Read failed' end
        value('z'..(i-1),label)
        value('d'..(i-1),day == 0 and '' or (day > 0 and '+' or '') .. day)
        value('t'..(i-1),n and clock(m,twelve) or '')
    end
    ignite.schedule(utc and (60-utc%60)*1000 or 5000)
end

local steps = {-60,60,-1,1}
local function allowed(i)
    local n = draft + steps[i]
    return n >= -720 and n <= 840
end

local function editor()
    value('offset',offset(draft))
    for i=1,4 do
        set(ui.b0+2*i-1,'color',allowed(i) and 0xfffc or 0xfff9)
    end
end

local function screen(i)
    slot = i
    for j=ui.home,ui.b5+1 do
        set(j,'visible',(j < ui.offset) == (not i) and 1 or 0)
    end
    if not i then refresh() return end
    ignite.schedule(0)
    draft = zones[i] or 0
    value('title',ru and 'Смещение UTC' or 'UTC offset')
    editor()
    -- The list and editor share four publication slots.
    value('z0',ru and '-1 ч' or '-1 h')
    value('z1',ru and '+1 ч' or '+1 h')
    value('z2',ru and '-1 м' or '-1 m')
    value('d0',ru and '+1 м' or '+1 m')
    value('remove',zones[i] and (ru and 'Удалить' or 'Remove') or (ru and 'Отмена' or 'Cancel'))
    value('save',ru and 'Сохранить' or 'Save')
end

local function tap(i)
    if i == 0 then
        if slot then screen() else ignite.action('role','launcher') end
    elseif not slot then screen(i)
    elseif i <= 4 then
        draft = draft + steps[i]
        editor()
    else
        local n = i == 6 and draft or nil
        if n == zones[slot] then screen() return end
        local err
        if n then err = ignite.storage_set(keys[slot],n)
        else err = ignite.storage_delete(keys[slot]) end
        if err == 0 then
            zones[slot] = n
            screen()
        else value('title',ru and 'Не сохранено' or 'Save failed') end
    end
end

local function hit(x,y)
    if x < 0 or y < 0 then return end
    if x < 58 and y < 56 then return 0 end
    if x < 12 or x >= 268 then return end
    if not slot then
        if y >= 84 and y < 228 and (y-84)%48 < 44 then
            local row = (y-84)//48+1
            if zones[row] ~= false then return row end
        end
    elseif y >= 110 and y < 158 and (x-12)%65 < 61 then
        local i = (x-12)//65+1
        if allowed(i) then return i end
    elseif y >= 172 and y < 220 then
        if x < 136 then return 5 elseif x >= 144 then return 6 end
    end
end

local function highlight(down)
    local node = held == 0 and ui.back or slot and ui.b0+2*(held-1) or ui.row0+4*(held-1)
    set(node,'color',down and pressed or held == 6 and accent or surface)
    if held == 6 then set(node+1,'color',down and 0xfffc or 0xfffd) end
end

local function event(kind,amount,x,y,id,at,minX,minY,maxX,maxY)
    if kind == 'time_changed' or kind == 'resume' then
        if not slot then refresh() end
    elseif kind == 'touch_down' and not pointer then
        pointer,held = id,hit(x,y)
        repeated = false
        if held then highlight(true) end
        if slot and steps[held] then ignite.schedule(450) end
    elseif kind == 'focus_lost' or kind == 'suspend' or pointer == id and
        (kind == 'touch_cancel' or kind == 'touch_up' or kind == 'touch_move' and
        (not minX or held ~= hit(minX,minY) or held ~= hit(maxX,maxY))) then
        local i = held
        if i then highlight(false) end
        held,pointer = nil,nil
        if slot then ignite.schedule(0) end
        if i and not repeated and kind == 'touch_up' and minX and
            i == hit(minX,minY) and i == hit(maxX,maxY) then tap(i) end
    end
end

screen()
return {event=event,update=function()
    if not slot then refresh()
    elseif steps[held] then
        tap(held)
        repeated = true
        if allowed(held) then ignite.schedule(120)
        else
            highlight(false)
            held = nil
            ignite.schedule(0)
        end
    end
end}
