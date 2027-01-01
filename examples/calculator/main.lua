-- Fixed point: eight integer and five fractional digits. LIMIT is exclusive.
local SCALE, LIMIT = 100000, 10000000000000
local keys = {
    7, 8, 9, 'clear', 'delete',
    4, 5, 6, '×', '÷',
    1, 2, 3, '+', '−',
    '±', 0, '.', '='
}
local operators = {['+'] = true, ['−'] = true, ['×'] = true, ['÷'] = true, ['='] = true}
local set = ignite.set
local magnitude, negative, place = 0, false, nil
local left, pending, failure
local mode = 'entry'

-- place is nil before the point, SCALE just after it, then the last digit's weight.
local function display()
    local text = (negative and '−' or '') .. (magnitude // SCALE)
    if place then
        text = text .. '.'
        local unit = SCALE // 10
        while unit >= place do
            text = text .. (magnitude // unit % 10)
            unit = unit // 10
        end
    end
    ignite.value('number', failure and '' or text)
    ignite.value('error', failure or '')
end

-- The last two cells form one wide equals key.
local function hit(x, y)
    if x < 10 or x >= 270 or y < 48 or y >= 228 then return end
    local index = 1 + (x - 10) // 52 + 5 * ((y - 48) // 45)
    return index == 20 and 19 or index
end

local function highlight(node, index)
    -- Keep the op count stable so a press can repaint just the dirty region.
    -- An underline keeps the pending operator distinct from a held key.
    local selected = node == ui.selected
    set(node, 'w', not index and 0 or selected and 24 or index == 19 and 100 or 48)
    if index then
        set(node, 'x', (selected and 24 or 12) + (index - 1) % 5 * 52)
        set(node, 'y', (selected and 84 or 50) + (index - 1) // 5 * 45)
    end
    if node == ui.pressed then
        set(ui.equals, 'color', index == 19 and 0xfffc or 0xfffd)
    end
end

local function reset()
    magnitude, negative, place = 0, false, nil
    mode, left, pending, failure = 'entry', nil, nil, nil
    highlight(ui.selected, nil)
end

local function calculate(a, op, b)
    if op == '+' then return a + b end
    if op == '−' then return a - b end
    local minus = (a < 0) ~= (b < 0)
    if a < 0 then a = -a end
    if b < 0 then b = -b end
    local result
    if op == '×' then
        -- Reject before multiplying. The largest accepted numerator is below 10^18.
        if a > 0 and b > (LIMIT * SCALE - SCALE // 2 - 1) // a then
            return LIMIT
        end
        result = (a * b + SCALE // 2) // SCALE
    else
        if b == 0 then return nil end
        result = (a * SCALE + b // 2) // b
    end
    return minus and -result or result
end

local function operation(index)
    local equals = keys[index] == '='
    if mode == 'waiting' and equals then return end
    local n = negative and -magnitude or magnitude
    if pending and mode ~= 'waiting' then
        n = calculate(left, keys[pending], n)
        if not n or n <= -LIMIT or n >= LIMIT then
            reset()
            local ru = ignite.read('system.locale.read', 'language_code') == 'ru'
            if n then
                failure = ru and 'Переполнение' or 'Overflow'
            else
                failure = ru and 'Деление на ноль' or 'Division by zero'
            end
            return
        end
    end
    negative, magnitude, place = n < 0, n < 0 and -n or n, nil
    if magnitude % SCALE ~= 0 then
        place = 1
        while magnitude % (place * 10) == 0 do place = place * 10 end
    end
    if equals then
        left, pending, mode = nil, nil, 'result'
    else
        left, pending, mode = n, index, 'waiting'
    end
    highlight(ui.selected, pending)
end

local function press(index)
    local key = keys[index]
    if operators[key] then
        if not failure then operation(index) end
        return
    end
    if key == 'clear' then
        reset()
        return
    end
    if failure then reset() end
    if key == 'delete' then
        if mode == 'waiting' then
            pending, left = nil, nil
            highlight(ui.selected, nil)
        elseif not place then
            magnitude = magnitude // (10 * SCALE) * SCALE
            if magnitude == 0 then negative = false end
        elseif place == SCALE then
            place = nil
        else
            place = place * 10
            magnitude = magnitude // place * place
        end
        mode = 'entry'
    elseif key == '±' then
        if mode == 'waiting' or (mode == 'result' and magnitude == 0) then
            magnitude, negative, place, mode = 0, false, nil, 'entry'
        end
        negative = not negative
    else
        if mode ~= 'entry' then magnitude, negative, place, mode = 0, false, nil, 'entry' end
        if key == '.' then
            place = place or SCALE
        elseif not place then
            if magnitude < LIMIT // 10 then magnitude = magnitude * 10 + key * SCALE end
        elseif place > 1 then
            place = place // 10
            magnitude = magnitude + key * place
        end
    end
end

local pointer, held
local function cancel()
    pointer, held = nil, nil
    highlight(ui.pressed, nil)
end

local function event(kind, value, x, y, id)
    if kind == 'focus_lost' or kind == 'suspend' or kind == 'resume' then
        cancel()
    elseif kind == 'touch_down' and not pointer then
        held = hit(x, y)
        if held then
            pointer = id
            highlight(ui.pressed, held)
        end
    elseif pointer and pointer == id then
        if kind == 'touch_cancel' or (kind == 'touch_move' and hit(x, y) ~= held) then
            cancel()
        elseif kind == 'touch_up' then
            local index = held
            cancel()
            if index == hit(x, y) then
                press(index)
                display()
            end
        end
    end
end

ignite.schedule(0)
reset()
cancel()
display()
return {update = function() end, event = event}
