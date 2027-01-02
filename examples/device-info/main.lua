local read, publish = ignite.read, ignite.value
local ru = read('system.locale.read','language_code') == 'ru'
local profile = read('system.info','profile')
local build = read('system.info','build_id')
local simulator = build == 'ignite-simulator'
local unknown = ru and 'Нет данных' or 'Unavailable'

publish('title',simulator and (ru and 'Симулятор' or 'Simulator') or
    (ru and 'Об устройстве' or 'Device info'))
publish('model',profile == 'flint_spark' and 'FlinT Spark' or
    profile and profile ~= '' and profile or unknown)
publish('label',ru and 'Сборка' or 'Build')
publish('build',build and build ~= '' and build or unknown)
publish('mode',ru and 'Питание' or 'Power mode')

local names = ru and {balanced='Сбалансированный',performance='Производительный',
    economy='Экономичный',watch_only='Только часы',night='Ночной'} or
    {balanced='Balanced',performance='Performance',economy='Economy',
    watch_only='Watch only',night='Night'}
local previous
local function refresh()
    local name = names[read('system.settings.read','power_profile')] or unknown
    if previous ~= name then
        publish('power',name)
        previous = name
    end
end

local pointer, x0, y0
local focused = true
local function cancel()
    if pointer then ignite.set(ui.back,'color',0xfffb) end
    pointer = nil
end
local function event(kind,_,x,y,id)
    if kind == 'suspend' or kind == 'focus_lost' then
        if kind == 'focus_lost' then focused = false end
        cancel()
        ignite.schedule(0)
    elseif (kind == 'resume' and focused) or (kind == 'focus_gained' and not focused) then
        focused = true
        refresh()
        ignite.schedule(2000)
    elseif kind == 'touch_down' and not pointer then
        if x >= 0 and x < 58 and y >= 0 and y < 56 then
            pointer,x0,y0 = id,x,y
            ignite.set(ui.back,'color',0xfffa)
        end
    elseif pointer and id == pointer then
        if kind == 'touch_cancel' then cancel()
        elseif kind == 'touch_move' or kind == 'touch_up' then
            local dx,dy = x-x0,y-y0
            if x < 0 or x >= 58 or y < 0 or y >= 56 or
                (dx < 0 and -dx or dx) + (dy < 0 and -dy or dy) > 8 then cancel()
            elseif kind == 'touch_up' then
                cancel()
                ignite.action('role','launcher')
            end
        end
    end
end

-- Third-party apps receive no event for power profile changes.
ignite.schedule(2000)
return {event=event, update=refresh}
