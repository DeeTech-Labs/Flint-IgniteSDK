-- One foreground component, two views. Only the current visit keeps a selection.
local selected, details = 1, false
local pointer, held, x0, y0
local set, value = ignite.set, ignite.value
local accent, background, text, surface, pressed = 0xfffe, 0xfffd, 0xfffc, 0xfffb, 0xfffa
local steps = {
    {'ignite init',
        {'Create a project', 'Choose a folder,', 'a watch face ID and', 'a publisher ID.'},
        {'Новый проект', 'Укажите папку,', 'ID циферблата', 'и ID издателя.'}},
    {'ignite build',
        {'Build a package', 'Pass project.json', 'and a path for the', 'output .ignit file.'},
        {'Сборка пакета', 'Укажите project.json', 'и путь к файлу', 'с расширением .ignit.'}},
    {'ignite run',
        {'Preview the app', 'Open the .ignit file.', 'Use --image to save', 'the final frame.'},
        {'Просмотр', 'Откройте файл .ignit.', 'Ключ --image сохранит', 'последний кадр.'}}
}
local cards = {ui.first, ui.second, ui.third}

local function paint()
    set(ui.back, 'color', held == 0 and pressed or surface)
    for i = 1, 3 do
        local card = cards[i]
        local active = i == selected and i ~= held
        set(card, 'color', i == held and pressed or active and accent or surface)
        set(card+1, 'color', active and background or accent)
        set(card+2, 'color', active and background or text)
        set(card+3, 'color', active and background or accent)
    end
end

local function show()
    local language = ignite.read('system.locale.read','language_code') == 'ru' and 3 or 2
    local copy = steps[selected][language]
    value('title', details and copy[1] or (language == 3 and 'Шаги Ignite' or 'Ignite Steps'))
    value('position', selected .. ' / 3')
    for i = 1, 3 do
        value('label' .. i, steps[i][language][1])
        value('line' .. i, copy[i+1])
    end
    value('command', steps[selected][1])
    -- Each view is a contiguous group of primitives in project.json.
    for i = ui.first, ui.panel-1 do set(i, 'visible', details and 0 or 1) end
    for i = ui.panel, ui.last do set(i, 'visible', details and 1 or 0) end
    paint()
end

local function activate(target)
    if target == 0 then
        if not details then return ignite.action('role','launcher') end
        details = false
    else
        selected, details = target, true
    end
    show()
end

local function hit(x,y)
    if x >= 0 and x < 58 and y >= 0 and y < 55 then return 0 end
    if details or x < 14 or x >= 266 or y < 55 or y >= 224 then return end
    if (y-55)%58 < 53 then return 1+(y-55)//58 end
end

local function cancel()
    pointer, held = nil, nil
    paint()
end

local function event(kind, amount, x, y, id, at, left, top, right, bottom, minS, minD, maxS, maxD)
    if kind == 'suspend' or kind == 'focus_lost' then
        cancel()
    elseif kind == 'preferences_changed' or kind == 'resume' or kind == 'focus_gained' then
        pointer, held = nil, nil
        show()
    elseif kind == 'touch_down' and not pointer then
        pointer, held, x0, y0 = id, hit(x,y), x, y
        paint()
    elseif pointer then
        if id ~= pointer then return end
        if kind == 'touch_cancel' then cancel()
        elseif kind == 'touch_move' or kind == 'touch_up' then
            -- Bounds include intermediate samples even if the finger returned.
            local s, d = x0+y0, x0-y0
            if not minS or hit(left,top) ~= held or hit(right,bottom) ~= held or
                s-minS > 8 or maxS-s > 8 or d-minD > 8 or maxD-d > 8 then
                held = nil
                paint()
            end
            if kind == 'touch_up' then
                local target = held
                pointer, held = nil, nil
                if target then activate(target) end
            end
        end
    elseif kind == 'rotate' and not details then
        if amount > 0 and selected < 3 then selected = selected + 1
        elseif amount < 0 and selected > 1 then selected = selected - 1 end
        show()
    elseif kind == 'press' then
        activate(details and 0 or selected)
    end
end

ignite.schedule(0)
return {update=show, event=event}
