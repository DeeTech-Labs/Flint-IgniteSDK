-- Theme tokens are resolved by Core at paint time.
local background, text, accent = 0xfffd, 0xfffc, 0xfffe
local surface, pressed, muted = 0xfffb, 0xfffa, 0xfff9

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
ignite.value('language', russian and 'RU' or 'EN')
ignite.value('timeout_label', russian and 'Тайм-аут экрана' or 'Screen timeout')
ignite.value('unit', russian and 'с' or 's')
ignite.value('seconds_label', russian and 'Секунды' or 'Seconds')
local pointer, selected, start_x, start_y
local ble, offset

local function toggle(track, thumb, value, key, enabled)
    ignite.set(track, 'color', enabled and accent or background)
    ignite.set(thumb, 'x', enabled and 226 or 174)
    ignite.set(thumb, 'color', enabled and background or muted)
    ignite.set(value, 'x', enabled and 172 or 192)
    ignite.set(value, 'color', enabled and background or text)
    ignite.value(key, enabled and on or off)
end

local function paint()
    ignite.set(ui.back_button, 'color', selected == 'back' and pressed or surface)
    ignite.set(ui.radio_card, 'color', selected == 'ble_toggle' and pressed or surface)
    ignite.set(ui.language_card, 'color', selected == 'language' and pressed or surface)
    ignite.set(ui.timeout_card, 'color', selected == 'screen_timeout' and pressed or surface)
    ignite.set(ui.seconds_card, 'color', selected == 'seconds' and pressed or surface)
    ignite.set(ui.motion_card, 'color', selected == 'motion' and pressed or surface)
    local minus, plus = selected == 'offset_down', selected == 'offset_up'
    ignite.set(ui.minus, 'color', minus and accent or background)
    ignite.set(ui.plus, 'color', plus and accent or background)
    ignite.set(ui.minus_mark, 'color', offset <= -720 and muted or minus and background or accent)
    local plus_color = offset >= 840 and muted or plus and background or accent
    ignite.set(ui.plus_mark, 'color', plus_color)
end

local function refresh()
    ble = read('ble_available', 0) == 1
    ignite.set(ui.radio_label, 'color', ble and text or muted)
    ignite.set(ui.radio_track, 'visible', ble and 1 or 0)
    ignite.set(ui.radio_thumb, 'visible', ble and 1 or 0)
    ignite.set(ui.radio_value, 'visible', ble and 1 or 0)
    ignite.set(ui.unavailable, 'visible', ble and 0 or 1)
    if ble then
        toggle(ui.radio_track, ui.radio_thumb, ui.radio_value, 'radio', read('ble_enabled', '0') == '1')
    end
    toggle(ui.seconds_track, ui.seconds_thumb, ui.seconds_value, 'seconds', read('show_seconds', '0') == '1')
    toggle(ui.motion_track, ui.motion_thumb, ui.motion_value, 'motion', read('reduce_motion', '0') == '1')
    offset = read('utc_offset_minutes', 0)
    local absolute = offset < 0 and -offset or offset
    local hours, minutes = absolute // 60, absolute % 60
    ignite.value('offset', (offset < 0 and '-' or '+') .. (hours < 10 and '0' or '') .. hours
        .. ':' .. (minutes < 10 and '0' or '') .. minutes)
    paint()
    ignite.schedule(0)
end

local function hit(x, y)
    if x < 0 or y < 0 then return nil end
    if y < 56 then
        if x < 58 then return 'back' end
        if x >= 188 and x < 272 then return 'language' end
        return nil
    end
    if x < 12 or x >= 268 then return nil end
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

local function event(kind, value, x, y, id)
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
            if action == 'back' then
                ignite.action('role', 'clock')
            else
                ignite.action('system', action)
                if action ~= 'screen_timeout' then ignite.schedule(1) end
            end
        end
    end
end

return {update = refresh, event = event}
