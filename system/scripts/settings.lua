set, publish = ignite.set, ignite.value
-- The VM is private to this Settings instance. Shared handlers and state use
-- its environment to keep the cold compiler within the Spark heap.
-- Each switch card precedes its label, track, thumb and value.
radio, seconds, motion = ui.radio_card, ui.seconds_card, ui.motion_card
-- Theme tokens are resolved by Core at paint time.
local background <const> = 0xfffd
local text <const> = 0xfffc
local accent <const> = 0xfffe
local surface <const> = 0xfffb
local pressed <const> = 0xfffa
local muted <const> = 0xfff9

function read(key)
    return (ignite.read('system.settings.read', key))
end
function label(key)
    return ignite.read('system.locale.read', key) or key
end

on, off = label('on'), label('off')
russian = label('language_code') == 'ru'
-- Reserve the contact fields before the first touch dispatch.
pointer, selected, start_x, start_y, page = false, false, 0, 0, false
ordinary = {'ble_toggle', false, 'screen_timeout', 'seconds', 'motion'}
formats = {'hour_format', 'date_format', 'week_start'}
dates = {dmy='31.12.2026', mdy='12/31/2026', ymd='2026-12-31'}
region = russian and 'Форматы' or 'Formats'
profiles = {'balanced', 'performance', 'economy', 'watch_only', 'night'}
-- Each row starts with a surface and its label. Reuse both on the profile page.
cards = {radio, ui.utc_card, ui.timeout_card, seconds, motion}
names = russian and {'Сбалансированный', 'Производительный', 'Экономичный', 'Только часы', 'Ночной'}
    or {'Balanced', 'Performance', 'Economy', 'Watch only', 'Night'}
publish('language', region)
publish('unit', russian and 'с' or 's')
publish('heading', russian and 'Питание' or 'Power')
publish('row1', label('bluetooth'))
publish('row3', russian and 'Тайм-аут экрана' or 'Screen timeout')
publish('row4', russian and 'Секунды' or 'Seconds')
publish('row5', label('motion'))

function toggle(track, key, enabled)
    local thumb, value = track + 1, track + 2
    set(track, 'color', enabled and accent or background)
    set(thumb, 'x', enabled and 226 or 174)
    set(thumb, 'color', enabled and background or muted)
    set(value, 'x', enabled and 172 or 192)
    set(value, 'color', enabled and background or text)
    publish(key, enabled and on or off)
end

function card(node, action)
    set(node, 'color', action and selected == action and pressed or surface)
end
function offsetButton(node, action, enabled)
    local down = selected == action
    set(node, 'color', down and accent or background)
    set(node + 1, 'color', not enabled and muted or down and background or accent)
end
function paint()
    card(ui.back_button, 'back')
    card(ui.language_card, page and 'language' or 'formats')
    for i = 1, 5 do card(cards[i], page and i or ordinary[i]) end
    if page then return end
    card(ui.title - 1, 'power')
    offsetButton(ui.utc_card + 2, 'offset_down', offset > -720)
    offsetButton(ui.utc_card + 4, 'offset_up', offset < 840)
end

function refresh()
    if page == 'formats' then
        publish('row1', (read(formats[1]) or '24') .. (russian and '-часовой формат' or '-hour clock'))
        publish('row2', (russian and 'Дата   ' or 'Date   ') .. dates[read(formats[2]) or 'dmy'])
        local monday = read(formats[3]) ~= 'sunday'
        publish('row3', russian and (monday and 'Неделя с понедельника' or 'Неделя с воскресенья')
            or (monday and 'Week starts Monday' or 'Week starts Sunday'))
    elseif page then
        local active = read('power_profile')
        for i = 1, 5 do
            publish('row' .. i, (profiles[i] == active and '→ ' or '') .. names[i])
        end
    else
        ble = read('ble_available') == 1
        set(radio + 1, 'color', ble and text or muted)
        for node = radio + 2, radio + 4 do set(node, 'visible', ble and 1 or 0) end
        set(radio + 5, 'visible', ble and 0 or 1)
        if ble then toggle(radio + 2, 'radio', read('ble_enabled') == '1') end
        toggle(seconds + 2, 'seconds', read('show_seconds') == '1')
        toggle(motion + 2, 'motion', read('reduce_motion') == '1')
        offset = read('utc_offset_minutes') or 0
        local absolute = offset < 0 and -offset or offset
        local hours, minutes = absolute // 60, absolute % 60
        publish('row2', 'UTC   ' .. (offset < 0 and '-' or '+') .. (hours < 10 and '0' or '') .. hours
            .. ':' .. (minutes < 10 and '0' or '') .. minutes)
    end
    paint()
    ignite.schedule(0)
end

function hit(x, y)
    if x < 0 or y < 0 then return nil end
    if y < 56 then
        if x < 58 then return 'back' end
        if x < 160 then return not page and 'power' or nil end
        if x >= 162 and x < 272 then return page and 'language' or 'formats' end
        return nil
    end
    if x < 12 or x >= 268 or y >= 231 then return nil end
    if page == 'formats' then
        local dy = y - 56
        return dy < 162 and dy % 54 < 49 and 1 + dy // 54 or nil
    end
    local row = 1 + (y - 56) // 35
    if page then return row end
    if row == 1 and not ble then return nil end
    if row == 2 then
        if x >= 153 and x < 203 and offset > -720 then return 'offset_down' end
        if x >= 203 and x < 253 and offset < 840 then return 'offset_up' end
        return nil
    end
    return ordinary[row]
end

function openPage(action)
    page = action
    set(ui.title - 1, 'visible', 0)
    for node = radio + 1, motion + 4 do set(node, 'visible', 0) end
    for i = 1, (page == 'power' and 5 or 3) do
        if page == 'formats' then
            set(cards[i], 'y', 56 + (i - 1) * 54)
            set(cards[i], 'h', 49)
            set(cards[i] + 1, 'y', 69 + (i - 1) * 54 + (i == 2 and 18 or 0))
        end
        set(cards[i], 'visible', 1)
        set(cards[i] + 1, 'visible', 1)
    end
    publish('heading', page == 'formats' and region or russian and 'Питание' or 'Power')
    publish('language', russian and 'RU' or 'EN')
    set(radio + 1, 'color', text)
    refresh()
end

function event(kind, value, x, y, id)
    if kind == 'focus_gained' and page then refresh() return end
    if kind == 'touch_cancel' or kind == 'focus_lost' or kind == 'suspend' then
        pointer, selected = false, false
    elseif kind == 'touch_down' and not pointer then
        pointer, start_x, start_y, selected = id, x, y, hit(x, y)
    elseif pointer == id and (kind == 'touch_move' or kind == 'touch_up') then
        local dx, dy = x - start_x, y - start_y
        if dx * dx + dy * dy > 64 or hit(x, y) ~= selected then selected = nil end
        if kind == 'touch_up' then
            local action = selected
            selected, pointer = false, false
            if action == 'power' or action == 'formats' then openPage(action)
            elseif action == 'back' then ignite.action('role', page and 'settings' or 'clock')
            elseif action then
                if profiles[action] then
                    action = page == 'formats' and formats[action] or 'power:' .. profiles[action]
                end
                ignite.action('system', action)
                if action ~= 'screen_timeout' then ignite.schedule(1) end
            end
        end
    else return end
    paint()
end
return {update = refresh, event = event}
