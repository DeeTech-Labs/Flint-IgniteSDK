local months = ru and {'Янв','Фев','Мар','Апр','Май','Июн','Июл','Авг','Сен','Окт','Ноя','Дек'}
    or {'Jan','Feb','Mar','Apr','May','Jun','Jul','Aug','Sep','Oct','Nov','Dec'}
local week = ru and {'Пн','Вт','Ср','Чт','Пт','Сб','Вс'} or {'Mo','Tu','We','Th','Fr','Sa','Su'}
local lengths = {31,28,31,30,31,30,31,31,30,31,30,31}

local year, month, first, count, pitch, today, failed
local slots = {}
local function days(y,m)
    if m == 2 and y%4 == 0 and (y%100 ~= 0 or y%400 == 0) then return 29 end
    return lengths[m]
end
local function jan(y)
    y = y-1
    return 365*y + y//4 - y//100 + y//400 - 719162
end
local function clear(title)
    value('title',title)
    for i=ui.box,ui.label+14 do set(i,'visible',0) end
end
local function grid()
    if failed or not year then
        clear(ru and 'Календарь' or 'Calendar')
        label(1,140,123,failed and readError or (ru and 'Задайте время' or 'Set time first'),muted)
        return
    end
    clear(months[month] .. ' ' .. year)
    label(14,72,32,'←',accent)
    label(15,248,32,'→',accent)
    local n = jan(year)
    for m=1,month-1 do n = n+days(year,m) end
    first,count = (n+3)%7,days(year,month)
    pitch = first+count > 35 and 25 or 30
    for i=1,7 do label(i,23+(i-1)*39,61,week[i],i>5 and accent or muted) end
    local prefix = year*100+month
    local marks = {}
    for i=1,16 do
        local t = slots[i]
        if t and t//1000000 == prefix then marks[t//10000%100] = true end
    end
    -- Body digits advance 12 px, spaces and middle dots 5 px. Each date uses 39 px.
    local d = 1
    for row=0,5 do
        if d > count then break end
        local col = row == 0 and first or 0
        local line, y = '',86+row*pitch
        local start = d
        for j=col,6 do
            if d > count then break end
            if today == prefix*100+d then
                box(1,7+j*39,y-19,33,24,pressed)
                box(2,14+j*39,y+2,19,2,accent)
            end
            line = line .. (marks[d] and '·' or ' ') .. two(d) .. '  '
            d = d+1
        end
        label(8+row,6+39*col+(d-start)*39//2,y,line)
    end
end
local function jump(date)
    if date then year,month = date//10000,date//100%100 end
    grid()
end
local function shift(delta)
    local index = year*12+month-1+delta
    if index >= 1970*12 and index < 2101*12 then
        year,month = index//12,index%12+1
        grid()
    end
end

local function tap(i)
    if i == 0 then ignite.action('role','launcher')
    elseif i == 41 then jump(read('today'))
    elseif i > 40 then shift(i == 42 and -1 or 1)
    else ignite.action('system','calendar.day.' .. (year*10000+month*100+i)) end
end
local function hit(x,y)
    if x < 0 or y < 0 or x >= 280 or y >= 240 then return end
    if x < 51 and y < 47 then return 0 end
    if failed or not year then return end
    if y < 44 then return x < 94 and 42 or x >= 222 and 43 or 41 end
    if y >= 67 and y < 224 and x >= 4 and x < 277 then
        local d = (y-67)//pitch*7+(x-4)//39-first+1
        if d > 0 and d <= count then return d end
    end
end
local function release()
    set(ui.box+2,'visible',0)
    set(ui.back,'color',surface)
    held = nil
end
local function event(kind,amount,x,y,id)
    if kind == 'touch_cancel' or kind == 'suspend' or kind == 'focus_lost' then
        release()
        pointer = nil
    elseif kind == 'touch_down' and not pointer then
        pointer,held,x0,y0,moved = id,hit(x,y),x,y,false
        if held == 0 then set(ui.back,'color',pressed)
        elseif held and held <= 31 then
            local n = first+held-1
            box(3,7+n%7*39,67+n//7*pitch,33,24,pressed)
        end
    elseif id == pointer and (kind == 'touch_move' or kind == 'touch_up') then
        local dx,dy = x-x0,y-y0
        if dx*dx+dy*dy > 64 or held ~= hit(x,y) then moved = true release() end
        if kind == 'touch_up' then
            local i = held
            pointer = nil
            release()
            if i and not moved then tap(i)
            elseif not failed and year and y0 >= 48 and dy*dy*4 < dx*dx and dx*dx >= 1600 then
                shift(dx < 0 and 1 or -1)
            end
        end
    end
end

local function update()
    if pointer then return end
    local date = read('today')
    if date ~= today then
        local follow = not year or today and year*100+month == today//100
        today = date
        jump(follow and today)
    end
end
local initial
for i=1,16 do
    local t,err = read('when.' .. i)
    if t then
        slots[i] = t
        initial = initial or t//10000
    elseif err ~= 7 then failed = true break end
end
today = read('today')
jump(read('selection') or today or initial)
ignite.schedule(1000)
return {event=event,update=update}
