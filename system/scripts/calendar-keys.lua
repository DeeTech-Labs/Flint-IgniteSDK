local function label(i,x,y,s,color)
    local n = ui.label+i-1
    set(n,'visible',1)
    set(n,'x',x)
    set(n,'y',y)
    set(n,'color',color or text)
    value('b' .. i,s)
end
local function box(i,x,y,w,h,color)
    local n = ui.box+i-1
    set(n,'visible',1)
    set(n,'x',x)
    set(n,'y',y)
    set(n,'w',w)
    set(n,'h',h)
    set(n,'color',color)
end
local alphabet = ru and {'А','Б','В','Г','Д','Е','Ё','Ж','З','И','Й','К','Л','М','Н','О','П','Р','С','Т','У','Ф','Х','Ц','Ч','Ш','Щ','Ъ','Ы','Ь','Э','Ю','Я','0','1','2','3','4','5','6','7','8','9','-'} or {'A','B','C','D','E','F','G','H','I','J','K','L','M','N','O','P','Q','R','S','T','U','V','W','X','Y','Z','0','1','2','3','4','5','6','7','8','9','-'}

local typed,group = {},0
local function keyboard()
    value('title',typed[#typed] or (ru and 'Название' or 'Title'))
    for i=1,12 do
        local letter = i == 11 and '←' or i == 12 and '→' or alphabet[group+i]
        local x,y = 14+(i-1)%4*64,56+(i-1)//4*42
        if letter then
            box(i,x,y,60,38,i>10 and accent or surface)
            label(i,x+30,y+26,letter,i>10 and bg or text)
        else
            set(ui.box+i-1,'visible',0)
            set(ui.label+i-1,'visible',0)
        end
    end
    label(13,77,210,ru and 'Пробел' or 'Space')
    label(14,207,210,ru and 'Готово' or 'Done',accent)
end
local function tap(i)
    if i == 0 or i == 14 and #typed == 0 then
        ignite.action('launch','system.calendar/edit')
    elseif i == 14 then
        ignite.action('system','calendar.title.' .. typed[#typed])
    elseif i == 12 then
        group = group+10
        if group >= #alphabet then group = 0 end
        keyboard()
    else
        if i == 11 then typed[#typed] = nil
        elseif #typed < 8 and (i ~= 13 or #typed > 0) then
            typed[#typed+1] = (typed[#typed] or '') .. (i == 13 and ' ' or alphabet[group+i])
        end
        value('title',typed[#typed] or (ru and 'Название' or 'Title'))
    end
end
local function hit(x,y)
    if x < 0 or y < 0 or x >= 280 or y >= 240 then return end
    if x < 58 and y < 56 then return 0 end
    if y >= 181 and y < 227 then return x < 140 and 13 or 14 end
    if x < 14 or x >= 266 or y < 56 or y >= 178 then return end
    local i = 1+(x-14)//64+(y-56)//42*4
    if i >= 11 or alphabet[group+i] then return i end
end
local function paint(i,down)
    if i == 0 then set(ui.back,'color',down and pressed or surface)
    elseif i and i <= 12 then
        set(ui.box+i-1,'color',down and pressed or i>10 and accent or surface)
        set(ui.label+i-1,'color',not down and i>10 and bg or text)
    elseif i then
        set(ui.label+i-1,'color',down and muted or i == 13 and text or accent)
    end
end
local function event(kind,amount,x,y,id)
    if kind == 'touch_cancel' or kind == 'suspend' or kind == 'focus_lost' then
        paint(held,false)
        held,pointer = nil,nil
    elseif kind == 'touch_down' and not pointer then
        pointer,held,x0,y0 = id,hit(x,y),x,y
        paint(held,true)
    elseif id == pointer and (kind == 'touch_move' or kind == 'touch_up') then
        local dx,dy = x-x0,y-y0
        if held and (dx*dx+dy*dy > 64 or held ~= hit(x,y)) then paint(held,false) held = nil end
        if kind == 'touch_up' then
            local i = held
            pointer,held = nil,nil
            paint(i,false)
            if i then tap(i) end
        end
    end
end
keyboard()
ignite.schedule(0)
return {event=event,update=function() end}
