local set, value = ignite.set, ignite.value
local months = {
    'January','February','March','April','May','June',
    'July','August','September','October','November','December'
}
local monthsRu = {
    'Январь','Февраль','Март','Апрель','Май','Июнь',
    'Июль','Август','Сентябрь','Октябрь','Ноябрь','Декабрь'
}
local week = {'Mo','Tu','We','Th','Fr','Sa','Su'}
local weekRu = {'Пн','Вт','Ср','Чт','Пт','Сб','Вс'}
local offsets = {0,31,59,90,120,151,181,212,243,273,304,334,365}
local lastMonth = 9999 * 12 - 1

-- Zero-based days from Monday, 1 January 0001 in the Gregorian calendar.
local function jan1(year)
    local y = year - 1
    return 365 * y + y // 4 - y // 100 + y // 400
end

local unixDay = jan1(1970)
local endTime = (jan1(10000) - unixDay) * 86400

local function start(year, month)
    local leap = year % 4 == 0 and (year % 100 ~= 0 or year % 400 == 0)
    return jan1(year) + offsets[month] + (month > 2 and leap and 1 or 0)
end

-- Lato at 21 px: digits and figure spaces advance 12 px, thin spaces 3 px.
-- A cell is two digits wide with a one-digit gap between cells.
local gap, pad = '\u{2007}', '\u{2009}\u{2009}'
local blank = gap .. gap

local shown, current, day, stamp, russian
-- A Core tick can deliver sixteen inputs under one instruction budget.
-- Apply every step in order, but read the clock and rebuild the grid only once.
local pending = false
local function navigate(delta)
    if shown and delta ~= nil then
        if delta == 0 then shown = current else shown = shown + delta end
        if shown < 0 then shown = 0 end
        if shown > lastMonth then shown = lastMonth end
    end
    if not pending then
        pending = true
        ignite.schedule(1)
    end
end

local function refresh()
    local redraw = pending
    pending = false
    local epoch = ignite.read('time.read')
    local offset = ignite.read('system.settings.read', 'utc_offset_minutes')
    local ru = ignite.read('system.locale.read', 'language_code') == 'ru'
    local ready = epoch ~= nil and offset ~= nil and epoch >= 1 and epoch < endTime - offset * 60
    if russian == nil or (shown ~= nil) ~= ready then
        for i = ui.prev, ui.first_row + 5 do
            if i ~= ui.title then set(i, 'visible', ready and 1 or 0) end
        end
        for i = ui.clock, ui.sync do set(i, 'visible', ready and 0 or 1) end
        set(ui.title, 'y', ready and 26 or 138)
    end
    if not ready then
        ignite.schedule(5000)
        if shown or russian ~= ru then
            value('title', ru and 'Время не задано' or 'Time not set')
            value('sync', ru and 'Сверьте время в Flare' or 'Sync time in Flare')
        end
        shown, current, stamp, russian = nil, nil, nil, ru
        return
    end
    local seconds = epoch + offset * 60
    ignite.schedule((60 - seconds % 60) * 1000)
    local days = seconds // 86400 + unixDay
    local changed = days ~= stamp or ru ~= russian
    if not changed and not redraw then return end
    if changed then
        local follow = shown == current
        -- Estimate from complete 400-year cycles, then correct at a year boundary.
        local year = days * 400 // 146097 + 1
        if days < jan1(year) then year = year - 1
        elseif days >= jan1(year + 1) then year = year + 1 end
        local month = 1
        while month < 12 and days >= start(year, month + 1) do month = month + 1 end
        current = (year - 1) * 12 + month - 1
        day = days - start(year, month) + 1
        if follow then shown = current end
        stamp, russian = days, ru
        for i = 1, 7 do value('w' .. i, (ru and weekRu or week)[i]) end
        local dd = day < 10 and '0' .. day or day
        local mm = month < 10 and '0' .. month or month
        value('today', ru and 'Сегодня · ' .. dd .. '.' .. mm or 'Today · ' .. mm .. '/' .. dd)
    end

    local year, month = shown // 12 + 1, shown % 12 + 1
    value('title', (russian and monthsRu or months)[month] .. ' ' .. year)
    local first = start(year, month)
    local count, skip = start(year, month + 1) - first, first % 7
    local rows = (skip + count + 6) // 7
    local step = rows == 6 and 25 or rows == 5 and 29 or 34
    local top = 154 - (rows - 1) * step // 2
    local d = 1 - skip
    for row = 1, 6 do
        local text = ''
        for col = 1, 7 do
            if d > count then break end
            local cell = d < 1 and blank or d < 10 and pad .. d .. pad or d
            text = text .. (col == 1 and '' or gap) .. cell
            d = d + 1
        end
        value('r' .. row, text)
        if row <= rows then set(ui.first_row + row - 1, 'y', top + (row - 1) * step + 8) end
    end
    local slot = skip + day - 1
    -- Outline today without changing the ink of the entire week.
    for i = 0, 1 do
        set(ui.mark+i, 'w', shown == current and 32-4*i or 0)
        if shown == current then
            set(ui.mark+i, 'x', 16 + slot % 7 * 36 + 2*i)
            set(ui.mark+i, 'y', top + slot // 7 * step - 12 + 2*i)
        end
    end
    set(ui.prev_mark, 'color', shown == 0 and 0xfff9 or 0xfffe)
    set(ui.next_mark, 'color', shown == lastMonth and 0xfff9 or 0xfffe)
end

local function hit(x, y)
    if not shown or x < 0 or x >= 280 or y < 0 or y >= 56 then return end
    if x < 58 then
        if shown > 0 then return -1 end
    elseif x >= 222 then
        if shown < lastMonth then return 1 end
    else return 0 end
end

local pointer, held, x0, y0
local buttons = {[-1] = ui.prev, [0] = ui.home, [1] = ui.next}
local function release()
    if held then set(buttons[held], 'color', 0xfffb) end
    held = nil
end

local function event(kind, amount, x, y, id)
    if kind == 'focus_lost' or kind == 'suspend' then
        release()
        pointer = nil
    elseif kind == 'resume' then
        refresh()
    elseif kind == 'focus_gained' then
        navigate()
    elseif kind == 'press' then
        navigate(0)
    elseif kind == 'rotate' and amount ~= 0 then
        navigate(amount)
    elseif kind == 'touch_down' and not pointer then
        pointer, held, x0, y0 = id, hit(x, y), x, y
        if held ~= nil then set(buttons[held], 'color', 0xfffa) end
    elseif pointer == id and kind == 'touch_cancel' then
        release()
        pointer = nil
    elseif pointer == id and (kind == 'touch_move' or kind == 'touch_up') then
        local dx, dy = x - x0, y - y0
        if held and (dx*dx + dy*dy > 100 or hit(x, y) ~= held) then
            release()
        end
        if kind == 'touch_up' then
            local action = held
            release()
            pointer = nil
            if action then navigate(action) end
        end
    end
end

return {update = refresh, event = event}
