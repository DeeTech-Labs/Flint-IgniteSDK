-- Shared card triples (surface, label, value) keep all four views in one scene.
-- The private Settings environment keeps the compiler within the Spark heap.
set, put, read = ignite.set, ignite.value, ignite.read
local settings <const> = 'system.settings.read'
function loc(k) return read('system.locale.read',k) or k end

-- Pages 0..3 are root, Display, Date & time and Power.
page, down = 0, 0
power = {'balanced', 'performance', 'economy', 'watch_only', 'night'}
-- Date & time reserves slot 1 for UTC and targets 5/6 for minus/plus.
formats = {false, 'hour_format', 'date_format', 'week_start', 'offset_down', 'offset_up'}

-- Nodes 2..16 are cards, 17..21 icons, 22..25 UTC controls,
-- 26..28 last sync, motion policy and the bound timeout.
-- Theme tokens: pressed/surface, background, muted/accent and text (0xfffc).
function paint()
    for i=1,count do set(i*3-1, 'color', down==i and 0xfffa or 0xfffb) end
    if page==2 then
        for i=1,2 do
            local n=20+2*i
            set(n, 'color', down==i+4 and 0xfffa or 0xfffd)
            set(n+1, 'color', ((i==1 and utc<=-720) or (i==2 and utc>=840)) and 0xfff9 or 0xfffe)
        end
    end
end

-- x and r are the label and centered value box origins.
function row(i, l, value, y, h, x, r)
    local n=i*3-1
    local t=y+(h-23)//2
    set(n,'y',y)
    set(n,'h',h)
    set(n+1,'x',x or 28)
    set(n+1,'y',t)
    set(n+2,'x',r or 156)
    set(n+2,'y',t)
    put('r'..i,page==3 and power[i]==active and '→ '..l or l)
    put('v'..i,value or '')
end

function update()
    local ru=loc('language_code')=='ru'
    count=(page==1 or page==2) and 4 or 5
    for i=11,16 do set(i,'visible',i<=count*3+1 and 1 or 0) end
    for i=17,21 do set(i,'visible',page==0 and 1 or 0) end
    for i=22,26 do set(i,'visible',page==2 and 1 or 0) end
    set(27,'visible',0)
    for i=28,30 do set(i,'visible',page==1 and 1 or 0) end
    set(12,'color',0xfffc)
    set(13,'color',0xfffe)
    if page==3 then
        -- No temporary table of translated names on each profile change.
        active=read(settings,'power_profile')
        row(1,ru and 'Сбалансированный' or 'Balanced',nil,10,40)
        row(2,ru and 'Производительный' or 'Performance',nil,55,40)
        row(3,ru and 'Экономичный' or 'Economy',nil,100,40)
        row(4,ru and 'Только часы' or 'Watch only',nil,145,40)
        row(5,ru and 'Ночной' or 'Night',nil,190,40)
    elseif page==2 then
        utc=read(settings,'utc_offset_minutes') or 0
        local v=utc<0 and -utc or utc
        local h,m=v//60,v%60
        row(1,'UTC  '..(utc<0 and '-' or '+')..(h<10 and '0' or '')..h..':'..(m<10 and '0' or '')..m,nil,10,42)
        row(2,ru and 'Формат' or 'Clock',read(settings,formats[2])..(ru and ' ч' or ' h'),55,47)
        local date=read(settings,formats[3])
        date=date=='ymd' and '2026-12-31' or date=='mdy' and '12/31/2026' or '31.12.2026'
        row(3,ru and 'Дата' or 'Date',date,105,47,28,129)
        local mon=read(settings,formats[4])~='sunday'
        row(4,ru and (mon and 'Неделя с понедельника' or 'Неделя с воскресенья')
            or (mon and 'Week starts Monday' or 'Week starts Sunday'),nil,155,47)
        put('sync',ru and 'Синхр.' or 'Last sync')
    elseif page==1 then
        put('unit',ru and 'с' or 's')
        light=read(settings,'brightness_supported')=='1'
        row(1,ru and 'Яркость' or 'Brightness',nil,10,62)
        set(3,'y',18)
        row(2,ru and 'Тайм-аут экрана' or 'Screen timeout',nil,77,44)
        row(3,ru and 'Секунды' or 'Seconds',loc(read(settings,'show_seconds')=='1' and 'on' or 'off'),126,44)
        local enabled=read(settings,'reduce_motion')~='1'
        row(4,ru and 'Анимации' or 'Animations',loc(enabled and 'on' or 'off'),175,55)
        if enabled and read(settings,'motion_reduced')==1 then
            set(12,'y',182)
            set(13,'y',182)
            set(27,'visible',1)
            put('note',ru and 'Пауза по профилю' or 'Paused by profile')
        end
    else
        ble=read(settings,'ble_available')==1
        row(1,ru and 'Экран' or 'Display','→',10,40,56,183)
        row(2,ru and 'Дата и время' or 'Date & time','→',55,40,56,183)
        row(3,ru and 'Питание' or 'Power','→',100,40,56,183)
        row(4,loc('bluetooth'),loc(ble and (read(settings,'ble_enabled')=='1' and 'on' or 'off') or 'ble_unavailable'),
            145,40,ble and 56 or 28,ble and 168 or 135)
        row(5,loc('language'),loc('locale_label'),190,40,56,151)
        set(20,'visible',ble and 1 or 0)
        set(12,'color',ble and 0xfffc or 0xfff9)
        set(13,'color',ble and 0xfffe or 0xfff9)
    end
    paint()
    ignite.schedule(0)
end

function hit(x,y)
    if x<14 or x>=266 or y<8 or y>=232 then return 0 end
    if page==2 then
        if y<54 then
            if x>=150 and x<204 and utc>-720 then return 5 end
            return x>=204 and x<258 and utc<840 and 6 or 0
        end
        if y>=205 or (y-55)%50>=47 then return 0 end
        return 2+(y-55)//50
    end
    if page==1 then
        if y<75 then return light and 1 or 0 end
        return y>=173 and 4 or 2+(y-75)//49
    end
    if page==0 and y>=143 and y<188 and not ble then return 0 end
    return (y-8)//45+1
end

function event(k,_,x,y,id,_,l,t,r,b,h,m,v,n)
    if k=='touch_down' and not pointer then
        pointer,sx,sy,down=id,x,y,hit(x,y)
    elseif (k=='touch_up' or k=='touch_move') and pointer==id then
        -- Check the entire coalesced path, including out-and-back motion.
        -- h,m,v,n are the minimum sum, minimum difference and corresponding maxima.
        if h<sx+sy-8 or v>sx+sy+8 or m<sx-sy-8 or n>sx-sy+8
            or hit(l,t)~=down or hit(r,b)~=down then down=0 end
        if k=='touch_up' then
            local i=down
            pointer,down=false,0
            if x-sx>=48 and (y-sy)*3<=(x-sx)*2 and (sy-y)*3<=(x-sx)*2 then
                if page==0 then ignite.action('role','clock') return end
                page=0
                return update()
            elseif i~=0 then
                local action
                if page==0 then
                    if i<=3 then
                        page=i
                        return update()
                    end
                    action=i==4 and 'ble_toggle' or 'language'
                elseif page==1 then
                    action=i==1 and 'brightness' or i==2 and 'screen_timeout' or i==3 and 'seconds' or 'motion'
                elseif page==2 then
                    action=formats[i]
                else
                    action='power:'..power[i]
                end
                ignite.action('system',action)
                -- Timeout is bound by Core. Other values need one post-action refresh.
                if action~='screen_timeout' and action~='brightness' then ignite.schedule(1) end
            end
        end
    elseif k=='touch_cancel' or k=='focus_lost' or k=='suspend' then pointer,down=false,0
    elseif k=='resume' or k=='preferences_changed' then return update()
    else return end
    paint()
end
return {event=event,update=update}
