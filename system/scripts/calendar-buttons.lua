-- Day list and event editor share button geometry for painting and hit testing.
local selected = read('selection')
local controls, page = {}, nil
local limit = ui.time and 7 or 4
for i=1,limit do controls[i] = {} end
local function clock(m) return two(m//60) .. ':' .. two(m%60) end
local function heading()
    return two(selected%100) .. '.' .. two(selected//100%100) .. '.' .. (selected//10000)
end

local function button(i,x,y,w,h,s,active)
    local c = controls[i]
    c.x,c.y,c.w,c.h,c.active = x,y,w,h,active
    box(i,x,y,w,h,active and accent or surface)
    label(i,x+w//2,y+h//2+7,s,active and bg or text)
end
local function clear(view,title)
    page = view
    value('title',title)
    for i=1,limit do controls[i].x = nil end
    for i=ui.box,ui.time or ui.label+4 do set(i,'visible',0) end
    ignite.schedule(0)
end

local function hit(x,y)
    if x >= 0 and x < 58 and y >= 0 and y < 56 then return 0 end
    for i=1,limit do
        local c = controls[i]
        if c.x and x >= c.x and y >= c.y and x < c.x+c.w and y < c.y+c.h then return i end
    end
end
local function paint(i,down)
    if i == 0 then set(ui.back,'color',down and pressed or surface)
    elseif i then
        local on = controls[i].active and not down
        set(ui.box+i-1,'color',down and pressed or on and accent or surface)
        set(ui.label+i-1,'color',on and bg or text)
    end
end
