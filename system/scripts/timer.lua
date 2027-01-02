-- Core owns both the countdown and the alert. This view only schedules repaints and held-button repeats.
local set, value = ignite.set, ignite.value
local ru = ignite.read('system.locale.read', 'language_code') == 'ru'
local surface <const> = 0xfffb
local pressed <const> = 0xfffa
local accent <const> = 0xfffe
local text <const> = 0xfffc
local background <const> = 0xfffd
local muted <const> = 0xfff9
local ready <const> = 0
local running <const> = 1
local paused <const> = 2
local elapsed <const> = 3
local state, duration, draft, pointer, held, x0, y0, repeated
local left, top, width, height = {}, {}, {}, {}
local quick = {60,300,900}
local padded = {'00','01','02','03','04','05','06','07','08','09'}

local function read(key)
    return ignite.read('system.settings.read', key)
end

local function two(n)
    return padded[n+1] or n
end

-- The renderer joins these fields in one clock label. Only single digits need padding.
local function clock(seconds)
    value('hour', two(seconds//3600))
    value('minute', two(seconds//60%60))
    value('second', two(seconds%60))
end

local function paint(i)
    if i == 0 then
        set(ui.back, 'color', held == i and pressed or surface)
        return
    end
    local n = ui.button + 2*(i-1)
    local disabled = i == 8 and draft == 0
    local active = i == 8 and not disabled
    set(n, 'color', held == i and pressed or active and accent or surface)
    set(n+1, 'color', disabled and muted or held ~= i and active and background or text)
end

local function button(i,x,y,w,h,label)
    local n = ui.button + 2*(i-1)
    left[i], top[i], width[i], height[i] = x,y,w,h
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
    local remaining = read('timer.left') or 0
    clock((remaining + 999)//1000)
    if state ~= ready then
        set(ui.fill,'visible',remaining > 0 and 1 or 0)
        set(ui.fill,'w',1 + 243 * remaining // (duration * 1000))
    end
    ignite.schedule(state == running and remaining > 0 and (remaining-1)%1000+1 or 0)
end

local function editValue()
    clock(draft)
    button(8,14,182,252,44,ru and 'Готово' or 'Done')
end

local function layout()
    state, duration = read('timer.state'), read('timer.duration')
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
        button(8,141,175,125,50,ru and 'Старт' or 'Start')
    else
        value('title',state == paused and (ru and 'Пауза' or 'Paused') or
            state == elapsed and (ru and 'Время вышло' or 'Time up') or (ru and 'Осталось' or 'Remaining'))
        value('detail',(ru and 'из ' or 'of ') .. two(duration//3600) .. ':'
            .. two(duration//60%60) .. ':' .. two(duration%60))
        if state ~= elapsed then
            button(7,14,175,108,50,ru and 'Сброс' or 'Reset')
            button(8,130,175,136,50,state == running and (ru and 'Пауза' or 'Pause')
                or (ru and 'Продолжить' or 'Resume'))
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
        local dx = left[i] and x-left[i]
        if dx and dx >= 0 and dx < width[i] and y >= top[i] and y < top[i]+height[i]
            and not (i == 8 and draft == 0) then return i end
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
        if state ~= read('timer.state') then layout()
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
