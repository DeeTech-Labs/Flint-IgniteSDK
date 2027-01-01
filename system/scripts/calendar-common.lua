-- Local dates use YYYYMMDD. Events keep their wall time across offset changes.
local set, value = ignite.set, ignite.value
local ru = ignite.read('system.locale.read','language_code') == 'ru'
local bg, text, accent, surface, pressed, muted = 0xfffd,0xfffc,0xfffe,0xfffb,0xfffa,0xfff9

local pointer,held,x0,y0,moved
local readError = ru and 'Ошибка чтения' or 'Read failed'
local function read(key)
    return ignite.read('system.settings.read','calendar.' .. key)
end
local function two(n) return (n<10 and '0' or '') .. n end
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
