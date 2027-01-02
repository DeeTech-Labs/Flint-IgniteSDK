local read, publish = ignite.read, ignite.value
local profile = read('system.info','profile')
local build = read('system.info','build_id')
local simulator = build == 'ignite-simulator' or build == 'desktop-simulator-v1'
local names = {
    balanced={'Balanced','Сбалансированный'},
    performance={'Performance','Производительный'},
    economy={'Economy','Экономичный'},
    watch_only={'Watch only','Только часы'},
    night={'Night','Ночной'}
}
local function refresh()
    local ru = read('system.locale.read','language_code') == 'ru'
    local mode = names[read('system.settings.read','power_profile')]
    local unknown = ru and 'Нет данных' or 'Unavailable'
    publish('title',simulator and (ru and 'Симулятор' or 'Simulator') or
        (ru and 'Об устройстве' or 'Device info'))
    publish('model',profile == 'flint_spark' and 'FlinT Spark' or
        profile and profile ~= '' and profile or unknown)
    publish('label',ru and 'Сборка' or 'Build')
    publish('build',build and build ~= '' and build or unknown)
    publish('mode',ru and 'Питание' or 'Power mode')
    publish('power',mode and mode[ru and 2 or 1] or unknown)
end

local pointer, x0, y0
local function cancel()
    if pointer then ignite.set(ui.back,'color',0xfffb) end
    pointer = nil
end
local function inside(x,y)
    return x >= 0 and x < 58 and y >= 0 and y < 56
end
local function reach(origin,lo,hi)
    local before,after = origin-lo,hi-origin
    return before > after and before or after
end
local function event(kind,_,x,y,id,at,minX,minY,maxX,maxY)
    if kind == 'suspend' or kind == 'focus_lost' then
        cancel()
    elseif kind == 'preferences_changed' or kind == 'resume' or kind == 'focus_gained' then
        refresh()
    elseif kind == 'touch_down' and not pointer then
        if inside(x,y) then
            pointer,x0,y0 = id,x,y
            ignite.set(ui.back,'color',0xfffa)
        end
    elseif pointer and id == pointer then
        if kind == 'touch_cancel' then cancel()
        elseif kind == 'touch_move' or kind == 'touch_up' then
            -- A coalesced move can end inside Back after leaving the target.
            if not minX or not inside(minX,minY) or not inside(maxX,maxY) or
                reach(x0,minX,maxX) + reach(y0,minY,maxY) > 8 then cancel()
            elseif kind == 'touch_up' then
                cancel()
                ignite.action('role','launcher')
            end
        end
    end
end

-- Core invokes update once at load. Subsequent refreshes are event-driven.
ignite.schedule(0)
return {event=event, update=refresh}
