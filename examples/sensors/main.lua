local interval = 5000
local retry = 1000
local timeout = interval + 1000  -- Allow for conversion and delivery latency.
local stale_handle = 14
local handle
ignite.value('temperature', 'unavailable')
ignite.value('status', 'Waiting for reading')
ignite.value('drops', 0)
ignite.schedule(retry)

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
        if dt == 0 then return end

        -- Sensor callbacks run before update and postpone this deadline.
        -- Silence can mean a revoke and regrant entirely between ticks.
        if handle then
            local code = ignite.sensors.unsubscribe(handle)
            if code ~= 0 and code ~= stale_handle then
                show_result(nil, code)
                ignite.schedule(retry)
                return
            end
        end
        local code
        handle, code = ignite.sensors.subscribe(0, 1, interval)
        if code == 0 then
            ignite.schedule(timeout)
        else
            show_result(nil, code)
            ignite.schedule(retry)
        end
    end,
    event = function(kind)
        if kind == 'press' then
            local sample, code = ignite.sensors.read(0, 1, false)
            show_result(sample, code)
        end
    end,
    sensor = function(id, sample, code, drops, finished)
        ignite.schedule(timeout)
        show_result(sample, code)
        ignite.value('drops', drops)
    end
}
