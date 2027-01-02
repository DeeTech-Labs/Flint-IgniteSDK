local handle
ignite.value('temperature', 'unavailable')
ignite.value('status', 'Waiting for reading')
ignite.value('drops', 0)
ignite.schedule(1000)

local function show_result(sample, code)
    if code == 0 then
        ignite.value('temperature', '' .. sample.values.temperature.x)
        ignite.value('status', 'OK (0)')
    elseif code == 5 then
        ignite.value('status', 'Permission denied (5)')
    elseif code == 7 then
        ignite.value('status', 'Unavailable (7)')
    else
        ignite.value('status', 'Error: ' .. code)
    end
end

return {
    update = function(dt)
        if dt > 0 and not handle then
            local code
            handle, code = ignite.sensors.subscribe(0, 1, 5000)
            -- A subscription handle is not a temperature reading.
            if code ~= 0 then
                show_result(nil, code)
            end
        end
    end,
    event = function(kind)
        if kind == 'press' then
            local sample, code = ignite.sensors.read(0, 1, false)
            show_result(sample, code)
        end
    end,
    sensor = function(id, sample, code, drops, finished)
        show_result(sample, code)
        ignite.value('drops', drops)
    end
}
