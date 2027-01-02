local moved
local function place(node,x,y)
    set(node,'x',x)
    set(node,'y',y)
    set(node,'visible',1)
end
local function label(i,x,y,s,color)
    place(ui.label+i-1,x,y)
    set(ui.label+i-1,'color',color or text)
    value('b' .. i,s)
end
local months = ru and {'Янв','Фев','Мар','Апр','Май','Июн','Июл','Авг','Сен','Окт','Ноя','Дек'}
    or {'Jan','Feb','Mar','Apr','May','Jun','Jul','Aug','Sep','Oct','Nov','Dec'}
local headers = ru and ui.week_ru or ui.label

local year, month, first, count, pitch, today, failed
local sunday, initial
local marked = {}
-- March starts the arithmetic year so February's leap day comes last.
local function monthStart(y,m)
    y = y+(m+9)//12-1
    return 365*y+y//4-y//100+y//400+(153*((m+9)%12)+2)//5
end
local function grid(date)
    if date then year,month = date//10000,date//100%100 end
    for i=ui.box,ui.week_ru+6 do set(i,'visible',0) end
    if failed or not year then
        value('title',ru and 'События' or 'Events')
        label(8,140,123,failed and (ru and 'Ошибка чтения' or 'Read failed') or (ru and 'Задайте время' or 'Set time first'),muted)
        return
    end
    value('title',months[month] .. ' ' .. year)
    set(ui.label+13,'visible',1)
    set(ui.label+14,'visible',1)
    local n = monthStart(year,month)
    first,count = (n+2+sunday)%7,monthStart(year,month+1)-n
    pitch = first+count > 35 and 25 or 30
    for day=0,6 do
        set(headers+day,'x',23+((day+sunday)%7)*39)
        set(headers+day,'visible',1)
    end
    local monthDate = year*10000+month*100
    -- Body digits advance 12 px, spaces and middle dots 5 px. Each date uses 39 px.
    local d = 1
    for row=0,5 do
        if d > count then break end
        local col = row == 0 and first or 0
        local line, y = '',86+row*pitch
        local start = d
        for j=col,6 do
            if d > count then break end
            if today == monthDate+d then
                place(ui.box,7+j*39,y-19)
                place(ui.box+1,14+j*39,y+2)
            end
            line = line .. (marked[monthDate+d] and '·' or ' ') .. (d<10 and '0' or '') .. d .. '  '
            d = d+1
        end
        label(8+row,6+39*col+(d-start)*39//2,y,line)
    end
end
local function shift(delta)
    local index = year*12+month-1+delta
    if index >= 1970*12 and index < 2101*12 then
        year,month = index//12,index%12+1
        grid()
    end
end

local function hit(x,y)
    if x < 0 or y < 0 or x >= 280 or y >= 240 then return end
    if x < 58 and y < 56 then return 0 end
    if failed or not year then return end
    if y < 48 then return x < 94 and 42 or x >= 222 and 43 or 41 end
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
local pending
local function update()
    local start = setting('week_start') == 'sunday' and 1 or 0
    if sunday ~= start and pointer then release() pointer = nil end
    if pointer then pending = true return end
    pending = nil
    local date
    if not failed then
        setting('time_source') -- Subscribe on load and after resume, even before the first RTC read.
        ignite.timer(1,read('day_delay') or 0,false)
        date = read('today')
        if not sunday then initial = read('selection') or date or initial end
    end
    if sunday ~= start or today ~= date then
        local follow = not year or today and year*100+month == today//100
        today,sunday = date,start
        grid(initial or follow and today)
        initial = nil
    end
end
local function event(kind,amount,x,y,id)
    if kind == 'timer' or kind == 'time_changed' or kind == 'resume' then
        update()
    elseif kind == 'touch_cancel' or kind == 'suspend' or kind == 'focus_lost' then
        release()
        pointer = nil
    elseif kind == 'touch_down' and not pointer then
        pointer,held,x0,y0,moved = id,hit(x,y),x,y,false
        if held == 0 then set(ui.back,'color',pressed)
        elseif held and held <= 31 then
            local n = first+held-1
            place(ui.box+2,7+n%7*39,67+n//7*pitch)
        end
    elseif id == pointer and (kind == 'touch_move' or kind == 'touch_up') then
        local dx,dy = x-x0,y-y0
        if dx*dx+dy*dy > 64 or held ~= hit(x,y) then moved = true release() end
        if kind == 'touch_up' then
            local i = held
            pointer = nil
            release()
            if i and not moved then
                if i == 0 then ignite.action('role','launcher')
                elseif i == 41 then grid(read('today'))
                elseif i > 40 then shift(i == 42 and -1 or 1)
                else ignite.action('system','calendar.day.' .. (year*10000+month*100+i)) end
            elseif not failed and year and y0 >= 48 and dy*dy*4 < dx*dx and dx*dx >= 1600 then
                shift(dx < 0 and 1 or -1)
            end
        end
    end
    if pending and not pointer and kind ~= 'suspend' then update() end
end

for i=1,16 do
    local t,err = read('when.' .. i)
    if t then
        local date = t//10000
        marked[date] = true
        initial = initial or date
    elseif err ~= 7 then failed = true break end
end
ignite.schedule(0)
return {event=event,update=update}
