local set, publish = ignite.set, ignite.value
-- A switch row stores its label, track, thumb and value immediately after its card.
local radio, seconds, motion = ui.radio_card, ui.seconds_card, ui.motion_card
-- Theme tokens are resolved by Core at paint time.
local background <const> = 0xfffd
local text <const> = 0xfffc
local accent <const> = 0xfffe
local surface <const> = 0xfffb
local pressed <const> = 0xfffa
local muted <const> = 0xfff9

local function read(key, fallback)
    local value, err = ignite.read('system.settings.read', key)
    if err ~= 0 then return fallback end
    return value
end
local function label(key)
    local value, err = ignite.read('system.locale.read', key)
    return err == 0 and value or key
end

local on, off = label('on'), label('off')
local russian = label('language_code') == 'ru'
local power_page
local profiles = {'balanced', 'performance', 'economy', 'watch_only', 'night'}
-- Each row starts with a surface and its label. Reuse both on the profile page.
local cards = {radio, ui.utc_card, ui.timeout_card, seconds, motion}
local names = russian and {'Сбалансированный', 'Производительный', 'Экономичный', 'Только часы', 'Ночной'}
    or {'Balanced', 'Performance', 'Economy', 'Watch only', 'Night'}
local pointer, selected, start_x, start_y
local ble, offset
publish('language', russian and 'RU' or 'EN')
publish('unit', russian and 'с' or 's')
publish('heading', russian and 'Питание →' or 'Power →')
publish('row1', label('bluetooth'))
publish('row3', russian and 'Тайм-аут экрана' or 'Screen timeout')
publish('row4', russian and 'Секунды' or 'Seconds')
publish('row5', label('motion'))

local function toggle(track, key, enabled)
    local thumb, value = track + 1, track + 2
    set(track, 'color', enabled and accent or background)
    set(thumb, 'x', enabled and 226 or 174)
    set(thumb, 'color', enabled and background or muted)
    set(value, 'x', enabled and 172 or 192)
    set(value, 'color', enabled and background or text)
    publish(key, enabled and on or off)
end

local function card(node, action)
    set(node, 'color', selected == action and pressed or surface)
end
local function paint()
    card(ui.back_button, 'back')
    card(ui.language_card, 'language')
    if power_page then
        for i = 1, 5 do card(cards[i], i) end
        return
    end
    set(ui.title, 'color', selected == 'power' and text or accent)
    card(radio, 'ble_toggle')
    card(ui.timeout_card, 'screen_timeout')
    card(seconds, 'seconds')
    card(motion, 'motion')
    local minus, plus = selected == 'offset_down', selected == 'offset_up'
    set(ui.minus, 'color', minus and accent or background)
    set(ui.plus, 'color', plus and accent or background)
    set(ui.minus_mark, 'color', offset <= -720 and muted or minus and background or accent)
    local plus_color = offset >= 840 and muted or plus and background or accent
    set(ui.plus_mark, 'color', plus_color)
end

local function refresh()
    if power_page then
        local active = read('power_profile', 'balanced')
        for i = 1, 5 do
            publish('row' .. i, (profiles[i] == active and '→ ' or '') .. names[i])
        end
        paint()
        ignite.schedule(0)
        return
    end
    ble = read('ble_available', 0) == 1
    set(radio + 1, 'color', ble and text or muted)
    for node = radio + 2, radio + 4 do set(node, 'visible', ble and 1 or 0) end
    set(radio + 5, 'visible', ble and 0 or 1)
    if ble then
        toggle(radio + 2, 'radio', read('ble_enabled', '0') == '1')
    end
    toggle(seconds + 2, 'seconds', read('show_seconds', '0') == '1')
    toggle(motion + 2, 'motion', read('reduce_motion', '0') == '1')
    offset = read('utc_offset_minutes', 0)
    local absolute = offset < 0 and -offset or offset
    local hours, minutes = absolute // 60, absolute % 60
    publish('row2', 'UTC   ' .. (offset < 0 and '-' or '+') .. (hours < 10 and '0' or '') .. hours
        .. ':' .. (minutes < 10 and '0' or '') .. minutes)
    paint()
    ignite.schedule(0)
end

local function hit(x, y)
    if x < 0 or y < 0 then return nil end
    if y < 56 then
        if x < 58 then return 'back' end
        if x < 184 then return not power_page and 'power' or nil end
        if x >= 188 and x < 272 then return 'language' end
        return nil
    end
    if x < 12 or x >= 268 or y >= 231 then return nil end
    if power_page then return 1 + (y - 56) // 35 end
    if y < 91 then return ble and 'ble_toggle' or nil end
    if y < 126 then
        if x >= 153 and x < 203 and offset > -720 then return 'offset_down' end
        if x >= 203 and x < 253 and offset < 840 then return 'offset_up' end
        return nil
    end
    if y < 161 then return 'screen_timeout' end
    if y < 196 then return 'seconds' end
    if y < 231 then return 'motion' end
end

local function openPower()
    power_page = true
    for node = radio + 1, motion + 4 do set(node, 'visible', 0) end
    for i = 1, 5 do
        set(cards[i], 'visible', 1)
        set(cards[i] + 1, 'visible', 1)
    end
    publish('heading', russian and 'Питание' or 'Power')
    set(radio + 1, 'color', text)
    refresh()
end

local function event(kind, value, x, y, id)
    if kind == 'focus_gained' and power_page then refresh() return end
    if kind == 'touch_cancel' or kind == 'focus_lost' or kind == 'suspend' then
        pointer, selected = nil, nil
        paint()
    elseif kind == 'touch_down' and pointer == nil then
        pointer, start_x, start_y = id, x, y
        selected = hit(x, y)
        paint()
    elseif (kind == 'touch_move' or kind == 'touch_up') and pointer == id then
        local dx, dy = x - start_x, y - start_y
        if selected and (dx * dx + dy * dy > 64 or hit(x, y) ~= selected) then
            selected = nil
            paint()
        end
        if kind == 'touch_up' then
            local action = selected
            pointer, selected = nil, nil
            if not action then return end
            paint()
            if action == 'power' then
                openPower()
            elseif action == 'back' then
                ignite.action('role', power_page and 'settings' or 'clock')
            else
                if profiles[action] then action = 'power:' .. profiles[action] end
                ignite.action('system', action)
                if action ~= 'screen_timeout' then ignite.schedule(1) end
            end
        end
    end
end

return {update = refresh, event = event}
