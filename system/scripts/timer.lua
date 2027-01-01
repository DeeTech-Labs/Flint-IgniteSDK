-- Core owns both the countdown and the alert. This view only schedules repaints and held-button repeats.
local set, value = ignite.set, ignite.value
local ru = ignite.read('system.locale.read', 'language_code') == 'ru'
local surface, pressed, accent, text, background, muted = 0xfffb, 0xfffa, 0xfffe, 0xfffc, 0xfffd, 0xfff9
local ready, running, paused, elapsed = 0, 1, 2, 3
local state, duration, draft, pointer, held, x0, y0, repeated
local controls, quick = {}, {60,300,900}
for i=1,8 do controls[i] = {} end

local function read(key)
    return ignite.read('system.settings.read', 'timer.' .. key)
end

local function two(n)
    return (n < 10 and '0' or '') .. n
end

local function clock(seconds)
    return two(seconds//3600) .. ':' .. two(seconds//60%60) .. ':' .. two(seconds%60)
end

local function paint(i)
    if i == 0 then
        set(ui.back, 'color', held == i and pressed or surface)
        return
    end
    local n, c = ui.button + 2*(i-1), controls[i]
    set(n, 'color', held == i and pressed or c.active and accent or surface)
    set(n+1, 'color', c.disabled and muted or held ~= i and c.active and background or text)
end

local function button(i,x,y,w,h,label,active,disabled)
    local c, n = controls[i], ui.button + 2*(i-1)
    c.x, c.y, c.w, c.h, c.active, c.disabled = x,y,w,h,active,disabled
    set(n, 'visible', x and 1 or 0)
    set(n+1, 'visible', x and 1 or 0)
    if not x then return end
    set(n, 'x', x)
    set(n, 'y', y)
    set(n, 'w', w)
    set(n, 'h', h)
    set(n+1, 'x', x+w//2)
    set(n+1, 'y', y+h//2+7)
    value('b' .. i,label)
    paint(i)
end

local function display()
    local left = read('left') or 0
    value('clock', clock((left + 999)//1000))
    if state ~= ready then
        set(ui.fill,'visible',left > 0 and 1 or 0)
        set(ui.fill,'w',1 + 243 * left // (duration * 1000))
    end
    ignite.schedule(state == running and left > 0 and (left-1)%1000+1 or 0)
end

local function editValue()
    value('clock', clock(draft))
    button(8,14,182,252,44,ru and 'Готово' or 'Done',draft > 0,draft == 0)
end

local function layout()
    state, duration = read('state'), read('duration')
    for i=1,8 do button(i) end
    local progress = state and state ~= ready
    set(ui.track,'visible',progress and 1 or 0)
    set(ui.fill,'visible',0)
    set(ui.detail,'visible',progress and 1 or 0)
    set(ui.clock,'visible',state and 1 or 0)
    set(ui.clock,'y',draft and 138 or 102)
    if not state then
        value('title',ru and 'Недоступно' or 'Unavailable')
        ignite.schedule(0)
        return
    end
    if draft then
        value('title',ru and 'Часы · Мин · Сек' or 'Hours · Min · Sec')
        for i=1,3 do
            local x = 12 + 87*(i-1)
            button(i,x,56,82,36,'+')
            button(i+3,x,141,82,36,'–')
        end
        editValue()
        return
    end
    if state == ready then
        value('title',ru and 'Отсчёт' or 'Countdown')
        for i=1,3 do
            button(i,12+87*(i-1),119,82,46,(quick[i]//60) .. (ru and ' мин' or ' min'))
        end
        button(7,14,175,119,50,ru and 'Задать' or 'Edit')
        button(8,141,175,125,50,ru and 'Старт' or 'Start',true)
    else
        value('title',state == paused and (ru and 'Пауза' or 'Paused') or
            state == elapsed and (ru and 'Время вышло' or 'Time up') or (ru and 'Осталось' or 'Remaining'))
        value('detail',(ru and 'из ' or 'of ') .. clock(duration))
        if state ~= elapsed then
            button(7,14,175,108,50,ru and 'Сброс' or 'Reset')
            button(8,130,175,136,50,state == running and (ru and 'Пауза' or 'Pause')
                or (ru and 'Продолжить' or 'Resume'),true)
        end
    end
    display()
end

local function action(command)
    local result = ignite.action('system','timer.' .. command)
    if result == 0 then draft = nil end
    layout()
    if result ~= 0 then value('title',ru and 'Недоступно' or 'Unavailable') end
end

local function tap(i)
    if i == 0 then
        if draft then
            draft = nil
            layout()
        else
            ignite.action('role','launcher')
        end
    elseif draft then
        if i == 8 then action('set.' .. draft) return end
        local column = (i-1)%3
        local unit = column == 0 and 3600 or column == 1 and 60 or 1
        local limit = column == 0 and 24 or 60
        local old = draft//unit%limit
        draft = draft + ((old + (i <= 3 and 1 or -1))%limit - old) * unit
        editValue()
    elseif state == ready then
        if i == 7 then
            draft = duration
            layout()
        else
            action('start.' .. (quick[i] or duration))
        end
    else
        action(i == 7 and 'reset' or state == running and 'pause' or 'resume')
    end
end

local function hit(x,y)
    if x >= 0 and x < 58 and y >= 0 and y < 56 then return 0 end
    for i=1,8 do
        local c = controls[i]
        if c.x and not c.disabled and x >= c.x and y >= c.y and x < c.x+c.w and y < c.y+c.h then return i end
    end
end

local function release()
    local old = held
    held = nil
    if draft then ignite.schedule(0) end
    if old then paint(old) end
end

local function event(kind,amount,x,y,id)
    if kind == 'touch_cancel' or kind == 'suspend' or kind == 'focus_lost' then
        pointer = nil
        release()
        if state ~= read('state') then layout()
        elseif state == running then display() end
    elseif kind == 'focus_gained' and not draft then
        layout()
    elseif kind == 'touch_down' and not pointer then
        pointer,held,x0,y0 = id,hit(x,y),x,y
        repeated = false
        if held then paint(held) end
        if draft and held and held >= 1 and held <= 6 then ignite.schedule(450) end
    elseif pointer == id and (kind == 'touch_move' or kind == 'touch_up') then
        local dx,dy = x-x0,y-y0
        if held and (dx*dx+dy*dy > 64 or held ~= hit(x,y)) then release() end
        if kind == 'touch_up' then
            local i = held
            pointer = nil
            release()
            if i and not repeated then tap(i) end
        end
    end
end

layout()
return {event=event, update=function()
    if draft and held and held >= 1 and held <= 6 then
        tap(held)
        repeated = true
        ignite.schedule(120)
    elseif state == running then
        display()
    end
end}
