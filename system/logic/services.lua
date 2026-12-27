local function label(key)
    local text, err = ignite.read('system.locale.read', key)
    return err == 0 and text or key
end
-- State 0..4, reason 1..8 and command 0..6, then the permission hint.
local words = label('language_code') == 'ru' and {
    'Стоп','Запуск','Работает','Пауза','Сбой',
    'Вручную','Доступ','Питание','Ресурсы','Обновление','Ошибка','Лимит','Выключение',
    'Пуск','Стоп','Пауза','Продолж.','Авто выкл','Авто вкл','Отозвать',
    'Дайте доступ в Flare'
} or {
    'Stopped','Starting','Running','Paused','Faulted',
    'User','Permission','Energy','Resources','Update','Error','Quota','Shutdown',
    'Start','Stop','Pause','Resume','Auto off','Auto on','Revoke',
    'Grant access in Flare'
}
local set, value = ignite.set, ignite.value
-- Slots 1..3 open rows, 4..7 issue commands, 8..10 navigate.
-- A card comprises surface/name/state/arrow. Each button is a surface and a label.
-- Name only the anchors to limit the generated ui table in the foreground VM.
local card, button = ui.card0, ui.button0
local nodes = {card, card+4, card+8, button, button+2, button+4, button+6,
    ui.prev_button, ui.prev_button+2, ui.back_button}
local slots, page, focus, detail = {[10]=true}, 0, 1, nil
local pointer, x0, y0, held, captured, keyboard
local function show(node, flag)
    set(node, 'visible', flag and 1 or 0)
end
-- Palette tokens: accent, background, text, surface, pressed, muted (0xfffe..0xfff9).
local function paint()
    for i = 1, 10 do
        local active = held == i or keyboard and focus == i
        local on = i == 4 and slots[i] == 0 or i == 6 and slots[i] == 5
        set(nodes[i], 'color', active and 0xfffa or on and 0xfffe or 0xfffb)
        if i >= 4 and i <= 7 then
            set(nodes[i]+1, 'color', not slots[i] and 0xfff9 or on and not active and 0xfffd or 0xfffc)
        end
    end
end

local function get(i)
    local index = page * 3 + i - 1
    if index <= 255 then return ignite.services.list(index) end
end
local function refresh(notice)
    local first, err = get(1)
    -- List calls become valid after Runtime activates this component.
    ignite.schedule(err == 13 and 1 or 1000)
    if page > 0 and not first then page = 0; first, err = get(1) end
    local row = first
    if detail then
        if detail.index > 1 then row = get(detail.index) end
        if row and row.package == detail.package and row.component == detail.component then
            if detail.generation ~= row.generation or detail.instance_id ~= row.instance_id
                or detail.state ~= row.state or detail.autostart ~= row.autostart then held = nil end
            row.index = detail.index
            detail = row
        else
            detail, held, row = nil, nil, first
        end
    end
    local empty = not first and err ~= 13
    set(ui.card0, 'x', empty and 112 or 12)
    set(ui.card0, 'y', empty and 68 or 56)
    set(ui.card0, 'w', empty and 56 or 256)
    set(ui.card0, 'h', empty and 56 or 54)
    for i = 1, 3 do
        local node = nodes[i]
        slots[i] = not detail and row
        show(node, row or empty and i == 1)
        show(node+1, row)
        show(node+2, row)
        show(node+3, slots[i])
        if row then
            if not detail then row.index = i end
            local reason = row.reason ~= 0 and words[row.reason+5]
            value('name'..(i-1), row.label)
            value('state'..(i-1), notice or words[row.state+1] .. (reason and ' / ' .. reason or ''))
            set(node+2, 'color', (notice or row.state == 2) and 0xfffe or 0xfff9)
        end
        row = slots[i] and get(i+1)
    end
    slots[8], slots[9] = not detail and page > 0, not not row
    for i = 8, 9 do show(nodes[i], slots[i]); show(nodes[i]+1, slots[i]) end
    show(ui.page, slots[8] or slots[9])
    value('page', page+1)
    local state, allowed = detail and detail.state, detail and detail.execute_granted
    slots[4] = state and state >= 1 and state <= 3 and 1 or allowed and 0
    slots[5] = state == 2 and 2 or state == 3 and 3
    slots[6] = allowed and (detail.autostart and 5 or 4)
    slots[7] = allowed and 6
    for i = 4, 7 do
        show(nodes[i], slots[4])
        show(nodes[i]+1, slots[4])
        value('action'..(i-4), words[(slots[i] or (i-4)*2)+14])
    end
    local hint = empty or detail and not slots[4]
    show(ui.symbol, empty)
    show(ui.empty, hint)
    show(ui.empty+1, hint and err ~= 4)
    if hint then
        local denied = detail or err == 5
        value('empty', label(denied and 'error_5' or err == 4 and 'error_4' or 'no_services'))
        value('hint', denied and words[21] or label('service_hint'))
    end
    if not slots[focus] or not keyboard and focus == 10 then
        focus = slots[4] and 4 or slots[1] and 1 or 10
    end
    paint()
end
local function hit(x, y)
    if y < 0 or x < 0 then return end
    if y < 56 then
        if x < 58 then return 10 end
        if not detail and x >= 178 and x < 266 then return x < 222 and 8 or 9 end
    elseif x >= 12 and x < 268 then
        if not detail and y < 230 then return (y-56)//58 + 1 end
        if detail and y >= 122 and y < 226 and (x < 137 or x >= 143) and (y < 172 or y >= 176) then
            return (y < 172 and 4 or 6) + (x >= 143 and 1 or 0)
        end
    end
end
local function event(kind, v, x, y, id)
    local slot
    if kind == 'touch_cancel' or kind == 'focus_lost' or kind == 'suspend' or kind == 'catalog_changed' then
        pointer, held, captured = nil, nil, nil
        if kind == 'catalog_changed' then refresh() else paint() end
        return
    elseif kind == 'touch_down' and not pointer then
        pointer, x0, y0, keyboard = id, x, y, false
        slot = hit(x, y)
    elseif pointer then
        if pointer ~= id then return end
        local dx, dy = x-x0, y-y0
        slot = dx*dx+dy*dy <= 64 and hit(x, y)
        if kind == 'touch_move' then
            if held and held ~= slot then held = nil; paint() end
            return
        end
        if kind ~= 'touch_up' then return end
        pointer = nil
    elseif kind == 'rotate' or kind == 'press' and v == 2 then
        keyboard, held = true, nil
        local step = v < 0 and -1 or 1
        if kind == 'press' then v = 1 end
        for i = 1, 10 do
            if v == 0 then break end
            focus = (focus-1+step)%10+1
            if slots[focus] then v = v-step end
        end
        paint()
        return
    elseif v ~= 2 and (kind == 'press' or kind == 'release') then
        keyboard, slot = true, focus
    else return end
    if kind == 'touch_down' or kind == 'press' then
        held = slots[slot] and slot
        captured = detail or slots[slot]
        paint()
        return
    end
    local target, old = held, captured
    held, captured = nil, nil
    if not target or target ~= slot or not slots[target] then paint(); return end
    if target == 10 then
        if not detail then ignite.action('role', 'launcher'); return end
        focus, detail = detail.index, nil
    elseif target >= 8 then
        page, focus = page + (target == 8 and -1 or 1), 1
    else
        -- Re-read on release. An intervening refresh or identity change cancels the gesture.
        local row = get(old.index)
        if row and row.package == old.package and row.component == old.component and
            row.generation == old.generation and row.instance_id == old.instance_id and
            row.state == old.state and row.autostart == old.autostart and
            row.execute_granted == old.execute_granted then
            if target <= 3 then
                detail, focus = old, 4
            else
                local e = ignite.services.control(slots[target], row.package, row.component)
                refresh(e ~= 0 and label('error_'..e))
                return
            end
        end
    end
    refresh()
end
return {update = function() refresh() end, event = event}
