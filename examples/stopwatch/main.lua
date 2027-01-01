local set, value = ignite.set, ignite.value
-- Theme tokens: accent, background, text, surface, pressed, muted (0xfffe..0xfff9).
local ru = ignite.read('system.locale.read', 'language_code') == 'ru'
-- UI strings by slot: controls 1..6, save feedback 7..9, state and errors 10..16.
local labels = ru and {
    'Старт', 'Пауза', 'Дальше', 'Круг', 'Сброс', 'Сохранить', 'Сохранено', 'Повторите',
    'Сбой записи', 'Секундомер', 'Идёт отсчёт', 'Нет кругов', 'Лимит', 'Сбой часов', 'Ошибка чтения', 'Пауза'
} or {
    'Start', 'Pause', 'Resume', 'Lap', 'Reset', 'Save', 'Saved', 'Retry',
    'Save failed', 'Stopwatch', 'Running', 'No laps', 'Limit', 'Clock error', 'Read failed', 'Paused'
}
-- With eight laps the bounded restore loop fits the 4096-instruction load budget.
local limit <const>, capacity <const> = 359999999, 8
local elapsed, laps, index = 0, {}, 0
-- While running, lastSample is the previous monotonic sample in milliseconds.
local lastSample, paused, notice, stored
local pointer, selected, x0, y0

-- One private write per result. Nine decimal digits per millisecond timestamp
-- preserve order, so the sandbox needs neither string.sub nor tonumber.
local offset <const> = 100000000
local function restore(record)
    if #record < 9 or #record > (capacity + 1) * 9 or #record % 9 ~= 0 then return end
    local prefix, times = '', {}
    for i = 0, #record // 9 - 1 do
        local lo, hi = offset, offset + limit
        while lo < hi do
            local mid = (lo + hi + 1) // 2
            if prefix .. mid <= record then lo = mid else hi = mid - 1 end
        end
        prefix = prefix .. lo
        times[i] = lo - offset
        if i > 0 and (times[i] <= (i > 1 and times[i-1] or 0) or times[i] > times[0]) then return end
    end
    if prefix == record and times[0] > 0 then
        elapsed, laps, index = times[0], times, #times
        laps[0] = nil
        paused, stored, notice = true, true, labels[7]
    end
end

local function save()
    local data = '' .. (offset + elapsed)
    for i = 1, #laps do data = data .. (offset + laps[i]) end
    local err = ignite.storage_set('result', data)
    stored = err == 0
    notice = labels[stored and 7 or err == 9 and 8 or 9]
end

local function two(n)
    return (n < 10 and '0' or '') .. n
end

local function minutes(ms)
    return two(ms // 60000 % 60) .. ':' .. two(ms // 1000 % 60)
end

local function digits()
    value('time', minutes(elapsed))
    value('fraction', '.' .. two(elapsed // 10 % 100))
    value('hours', elapsed >= 3600000 and two(elapsed // 3600000) .. (ru and 'ч' or 'h') or '')
    set(ui.progress, 'w', elapsed % 60000 * 248 // 60000)
end

local function paint()
    set(ui.save, 'color', selected == 'save' and 0xfffa or 0xfffb)
    set(ui.save_label, 'color', selected == 'save' and 0xfffc or 0xfffe)
    set(ui.lap, 'color', selected == 'next' and 0xfffe or index > 0 and 0xfffc or 0xfff9)
    set(ui.left, 'color', selected == 'left' and 0xfffa or 0xfffb)
    set(ui.right, 'color', elapsed == limit and 0xfffb or selected == 'right' and 0xfffa or 0xfffe)
    set(ui.right_label, 'color', elapsed == limit and 0xfff9 or selected == 'right' and 0xfffc or 0xfffd)
end

local function controls()
    local show = paused and elapsed > 0 and not stored
    set(ui.save, 'visible', show and 1 or 0)
    set(ui.save_label, 'visible', show and 1 or 0)
    set(ui.status, 'x', show and 74 or 140)
    value('status', notice or labels[lastSample and 11 or paused and 16 or 10])
    value('left', labels[paused and 5 or #laps == capacity and 13 or 4])
    set(ui.left_label, 'color', (paused or (lastSample and #laps < capacity)) and 0xfffc or 0xfff9)
    value('right', labels[lastSample and 2 or paused and 3 or 1])
end

local function lapRow()
    if index > 0 then
        local ms = laps[index] - (index > 1 and laps[index-1] or 0)
        local hours = ms >= 3600000 and two(ms // 3600000) .. ':' or ''
        value('lap', labels[4] .. ' ' .. index .. '/' .. #laps .. '   ' .. hours .. minutes(ms)
            .. '.' .. two(ms // 10 % 100) .. (#laps > 1 and '  →' or ''))
    else
        value('lap', labels[12])
    end
end

-- Use the release timestamp when the host delivers a batch of contacts.
-- Scheduled updates sample the same monotonic clock, never the capped dt.
local function sample(at)
    local now = ignite.read('time.monotonic')
    if not now or (lastSample and now < lastSample) then
        selected = nil
        lastSample, paused, notice = nil, true, labels[14]
        ignite.schedule(0)
        return
    end
    if at and at > 0 and at <= now and (not lastSample or at >= lastSample) then now = at end
    if lastSample then
        local delta = now - lastSample
        if delta >= limit - elapsed then
            selected = nil
            elapsed, lastSample, paused, notice = limit, nil, true, labels[13]
            ignite.schedule(0)
            return
        end
        elapsed, lastSample = elapsed + delta, now
    end
    return now
end

local function hit(x, y)
    if x < 12 or x >= 268 then return end
    if y >= 5 and y < 51 and x >= 143 and paused and elapsed > 0 and not stored then return 'save' end
    if y >= 125 and y < 168 and #laps > 1 then return 'next' end
    if y >= 170 and y < 222 then
        if x < 136 and (paused or (lastSample and #laps < capacity)) then return 'left' end
        if x >= 144 and elapsed < limit then return 'right' end
    end
end

local function act(action, at)
    if action == 'next' and #laps > 1 then
        index = index % #laps + 1
        lapRow()
    elseif action == 'right' and elapsed < limit then
        local now = sample(at)
        if now then
            if lastSample then
                lastSample, paused, notice = nil, true, nil
                ignite.schedule(0)
            elseif ignite.schedule(40) == 0 then
                lastSample, paused, notice, stored = now, nil, nil, nil
            else
                notice = labels[14]
            end
        end
        digits()
        controls()
    elseif action == 'left' and paused then
        elapsed, laps, index = 0, {}, 0
        paused, notice, stored = nil, nil, nil
        lapRow()
        digits()
        controls()
    elseif action == 'left' and lastSample and #laps < capacity then
        if sample(at) and elapsed > (laps[#laps] or 0) then
            index = #laps + 1
            laps[index] = elapsed
            lapRow()
        end
        if not lastSample or #laps == capacity then controls() end
        digits()
    elseif action == 'save' and paused and elapsed > 0 and not stored then
        save()
        controls()
    end
    if at or elapsed == limit or action == 'left' then paint() end
end

local function update()
    if not lastSample or not sample() then
        controls()
        lapRow()
        paint()
    end
    digits()
end

local function event(kind, amount, x, y, id, at)
    if (kind == 'touch_cancel' and pointer == id) or kind == 'focus_lost' or kind == 'suspend' then
        pointer, selected = nil, nil
        paint()
    elseif kind == 'resume' then
        update()
    elseif kind == 'touch_down' and not pointer then
        pointer, selected, x0, y0 = id, hit(x, y), x, y
        paint()
    elseif (kind == 'touch_move' or kind == 'touch_up') and pointer == id then
        local dx, dy = x - x0, y - y0
        if selected and (dx*dx + dy*dy > 64 or selected ~= hit(x, y)) then
            selected = nil
            paint()
        end
        if kind == 'touch_up' then
            local action = selected
            pointer, selected = nil, nil
            if action then act(action, at) end
        end
    elseif pointer then
        return
    elseif kind == 'press' then
        act('right')
    elseif kind == 'hold' then
        act(paused and 'save' or 'left')
    elseif kind == 'rotate' and amount ~= 0 then
        act('next')
    end
end

local record, err = ignite.storage_get('result')
if err == 0 then restore(record) end
if err ~= 7 and not stored then notice = labels[15] end
value('save', labels[6])
ignite.schedule(0)
return {event = event, update = update}
