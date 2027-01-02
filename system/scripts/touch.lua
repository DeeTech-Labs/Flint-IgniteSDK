-- Four complete rows. Position is in millipixels and velocity in millipixels/s.
local pitch <const> = 56
local step <const> = 56000
local function abs(x) return x<0 and -x or x end
local function clamp(x,a,b) return x<a and a or x>b and b or x end
local p,v,target,limit=0,0,0,0
local count=0
local finger,x0,y0,origin,last_y,last_at,motion_at,axis
local pressed,interval,settling=-1,0,false
local draw,activate

local function snap(value)
    return clamp((value+step//2)//step*step,0,limit)
end

local function seek(value)
    finger=nil
    pressed=-1
    p=snap(value)
    target=p
    v=0
    settling=false
    ignite.schedule(0)
    draw()
end

local function hit(x,y,extent)
    if x<8 or x>=272 or y<8 or y>=232 then return -1 end
    -- The visible indicator accepts drags but never selects a row.
    if not extent and limit>0 and x>=269 and y>=43 and y<197 then return -1 end
    local row=(p//1000+y-8)//pitch
    return row>=0 and row<count and row or -1
end

local function touch(kind,x,y,id,at,x1,y1,x2,y2)
    if kind=='touch_cancel' or kind=='focus_lost' or kind=='suspend' then
        seek(p)
    elseif kind=='touch_down' and not finger then
        finger,x0,y0,origin=id,x,y,p
        last_y,last_at,motion_at=y,at,at
        axis=0
        -- Catching a moving list stops it without opening the row under the finger.
        pressed=settling and -1 or hit(x,y)
        interval=0
        if ignite.read('system.settings.read','motion_reduced')~=1 then
            interval=ignite.read('system.settings.read','power_profile')=='performance' and 16 or 24
        end
        settling=false
        v=0
        ignite.schedule(0)
        draw()
    elseif finger==id and (kind=='touch_move' or kind=='touch_up') then
        local dx,dy=x-x0,y-y0
        if axis==0 and abs(dx)+abs(dy)>8 then
            axis=abs(dx)>abs(dy) and 1 or 2
            pressed=-1
        end
        if axis==2 and limit>0 then
            p=origin-dy*1000
            if interval==0 then p=clamp(p,0,limit)
            elseif p<0 then p=p//5 elseif p>limit then p=limit+(p-limit)//5 end
            if at>last_at and y~=last_y then
                v=(v+clamp((last_y-y)*1000000//(at-last_at),-1800000,1800000))//2
                motion_at=at
            end
            last_at,last_y=at,y
        end
        -- Bounds prove a row exit. Only sampled points can hit the track.
        if pressed>=0 and (hit(x1,y1,true)~=pressed or hit(x2,y2,true)~=pressed or
            hit(x,y)~=pressed) then pressed=-1 end
        if kind=='touch_move' then
            draw()
            return
        end
        finger=nil
        local index=pressed
        pressed=-1
        if axis==1 and dx>=56 and dx*2>=abs(dy)*3 then
            seek(p)
            ignite.action('role','clock')
        elseif axis==0 and index>=0 and index==hit(x,y) then
            draw()
            activate(index,last_at>0 and at-last_at>=600)
        elseif interval==0 or limit==0 or axis~=2 then
            seek(p)
        else
            if at-motion_at>80 then v=0 end
            target=snap(p+v*110//1000)
            settling=true
            ignite.schedule(interval)
            draw()
        end
    end
end

local function update(dt)
    if not settling then return end
    -- The first tick can include time spent idle before the release.
    local remaining=clamp(dt,0,48)
    while remaining>0 do
        local ms=remaining>8 and 8 or remaining
        remaining=remaining-ms
        local a=(-484*(p-target)-44*v)
        v=v+a*ms//1000
        p=p+v*ms//1000
    end
    if abs(p-target)<500 and abs(v)<5000 then seek(target) else draw() end
end
