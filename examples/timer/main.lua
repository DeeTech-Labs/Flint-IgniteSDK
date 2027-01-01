local set, value = ignite.set, ignite.value
local ru = ignite.read('system.locale.read', 'language_code') == 'ru'
local titles = ru and {'Таймер', 'Отсчёт', 'Пауза', 'Готово', 'Ошибка'}
                  or {'Timer', 'Running', 'Paused', "Time's up", 'Error'}
local actions = ru and {'Старт', 'Пауза', 'Продолжить', 'Ещё раз', 'Заново'}
                   or {'Start', 'Pause', 'Resume', 'Again', 'Retry'}
local presets = {30000, 60000, 300000, 900000}
value('p0', ru and '30 с' or '30 s')
local minutes = ru and ' м' or ' m'
for i = 2, 4 do value('p' .. (i-1), presets[i] // 60000 .. minutes) end
value('reset', ru and 'Сброс' or 'Reset')
value('repeat', ru and 'Повтор' or 'Repeat')

local READY <const>, RUNNING <const>, PAUSED <const>, DONE <const>, FAILED <const> = 1, 2, 3, 4, 5
local mode, duration, left, unit = nil, 300000, 300000, 60000
local stamp, repeating, silent = 0, false, false
local pointer, held, x0, y0
local focus, keyboard = 1, false
local accent <const>, bg <const>, text <const> = 0xfffe, 0xfffd, 0xfffc
local pressed <const>, muted <const> = 0xfffa, 0xfff9
local disabled
-- Slots: main action, reset, repeat, minus, minutes, seconds, plus, presets.
local centers = {194, 62, 176, 34, 99, 181, 246, 42, 107, 172, 237}
local edges = {204, 204, 40, 89, 106, 106, 89}
local function highlight()
    local slot = held or keyboard and focus
    set(ui.primary-2, 'color', held == 2 and pressed or 0xfffb)
    set(ui.primary, 'color', held == 1 and pressed or accent)
    set(ui.primary+1, 'color', held == 1 and text or bg)
    set(ui.focus, 'visible', slot and 1 or 0)
    if slot then
        set(ui.focus, 'x', centers[slot]-17)
        set(ui.focus, 'y', edges[slot] or 149)
        set(ui.focus, 'color', held and text or slot == 1 and bg or accent)
    end
end

local function display()
    -- Publish integer digits to avoid allocating a fresh string on every tick.
    local n = (left + 999) // 1000
    value('m1', n // 600)
    value('m2', n // 60 % 10)
    value('s1', n % 60 // 10)
    value('s2', n % 10)
    if mode == READY then
        disabled = duration == 1000 and 4 or duration == 5999000 and 7 or nil
        set(ui.minus+1, 'color', disabled == 4 and muted or accent)
        local plus = disabled == 7 and muted or accent
        set(ui.minus+3, 'color', plus)
        set(ui.minus+4, 'color', plus)
    end
    set(ui.bar, 'w', (232 * left + duration-1) // duration)
end

local function change(nextMode)
    if (mode == READY) ~= (nextMode == READY) then
        -- Editor and countdown occupy the same space, in adjacent node groups.
        local editing = nextMode == READY and 1 or 0
        for i = ui.minus, ui.clock-1 do set(i, 'visible', editing) end
        for i = ui.clock, ui.detail do set(i, 'visible', 1-editing) end
    end
    if mode ~= nextMode then mode, held, focus = nextMode, nil, 1 end
    value('title', titles[mode])
    value('action', actions[mode])
    set(ui.title, 'color', mode == DONE and accent or text)
    local info = ru and 'Пока открыт' or 'While open'
    if mode == FAILED then info = ru and 'Нет отсчёта' or 'Timer unavailable'
    elseif silent then info = ru and 'Без звука' or 'No sound'
    elseif mode == DONE then info = ru and 'Завершено' or 'Completed' end
    local m, s = duration // 60000, duration // 1000 % 60
    value('detail', m // 10 .. m % 10 .. ':' .. s // 10 .. s % 10 .. '  ·  ' .. info)
    display()
end

local function schedule()
    -- Wake at the next displayed second, including a partial second after resume.
    local delay = mode == RUNNING and (left-1) % 1000 + 1 or 0
    if ignite.schedule(delay) ~= 0 then change(FAILED) end
end

local function advance()
    local now = ignite.read('time.monotonic')
    if not now or now < stamp then
        change(FAILED)
        return
    end
    left, stamp = left - (now - stamp), now
    if left > 0 then
        display()
        return
    end
    -- One alert per dispatch. Retain the phase even after many missed cycles.
    silent = ignite.beep(1600, 300) ~= 0
    if repeating then
        left = duration - (-left) % duration
        change(RUNNING)
    else
        left = 0
        change(DONE)
    end
end

local function activate(slot)
    if slot == 2 then
        if mode == READY then
            duration, repeating, unit = 300000, false, 60000
            set(ui.unit, 'x', 66)
        end
        left, silent = duration, false
        change(READY)
        schedule()
    elseif slot == 1 or slot == 3 then
        -- Core delivers input before due updates. A late pause must not restart a finished timer.
        if mode == RUNNING then
            advance()
            if mode ~= RUNNING then schedule(); return end
        end
        if slot == 3 then
            repeating = not repeating
        elseif mode == RUNNING then
            change(PAUSED)
        else
            if mode ~= PAUSED then left, silent = duration, false end
            stamp = ignite.read('time.monotonic')
            change(stamp and RUNNING or FAILED)
        end
        schedule()
    elseif mode == READY then
        if slot == 5 or slot == 6 then
            unit = slot == 5 and 60000 or 1000
            set(ui.unit, 'x', slot == 5 and 66 or 148)
        elseif slot >= 8 then
            duration = presets[slot-7]
        else
            duration = duration + (slot == 4 and -unit or unit)
            if duration < 1000 then duration = 1000 end
            if duration > 5999000 then duration = 5999000 end
        end
        left = duration
        display()
    end
    if slot == 2 or slot == 3 then
        set(ui.track, 'color', repeating and accent or pressed)
        set(ui.knob, 'x', repeating and 238 or 221)
        set(ui.knob, 'color', repeating and bg or text)
    end
end

local function hit(x, y)
    if x < 0 or x >= 280 or y < 0 or y >= 212 then return end
    if y < 44 and x >= 130 then return 3 end
    if y >= 164 then
        if x >= 10 and x < 116 then return 2 end
        if x >= 119 and x < 270 then return 1 end
    elseif mode == READY and y >= 44 then
        if y < 112 then
            if x < 56 then return 4 end
            if x >= 224 then return 7 end
            return x < 140 and 5 or 6
        elseif x >= 12 and x < 267 and (x-12) % 65 < 60 then
            return 8 + (x-12) // 65
        end
    end
end

local function event(kind, v, x, y, id)
    if kind == 'suspend' or kind == 'focus_lost' or (kind == 'touch_cancel' and pointer == id) then
        held, pointer, keyboard = nil, nil, false
    elseif kind == 'resume' then
        if mode == RUNNING then advance(); schedule() end
        highlight()
        return
    elseif kind == 'touch_down' and not pointer then
        pointer, x0, y0, keyboard, held = id, x, y, false, hit(x, y)
        if held == disabled then held = nil end
    elseif pointer then
        if pointer ~= id or (kind ~= 'touch_move' and kind ~= 'touch_up') then return end
        local dx, dy = x-x0, y-y0
        if dx*dx + dy*dy > 100 or hit(x, y) ~= held then held = nil end
        if kind == 'touch_up' then
            local slot = held
            pointer, held, focus = nil, nil, 1
            if slot then activate(slot) end
        end
    elseif kind == 'rotate' or kind == 'press' and v == 2 then
        local count = mode == READY and 11 or 3
        focus = (focus-1 + (kind == 'press' and 1 or v)) % count + 1
        keyboard, held = true, nil
    elseif kind == 'press' then
        keyboard, held = true, focus
    elseif kind == 'release' and v ~= 2 and held then
        held = nil
        activate(focus)
    else return end
    if keyboard and focus == disabled then
        focus = focus + (kind == 'rotate' and v < 0 and -1 or 1)
    end
    highlight()
end

change(READY)
highlight()
schedule()
return {
    update = function()
        if mode == RUNNING then
            advance()
            schedule()
            if mode ~= RUNNING then highlight() end
        end
    end,
    event = event
}
