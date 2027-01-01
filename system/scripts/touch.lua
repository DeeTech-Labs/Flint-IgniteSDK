-- Launcher scroll in millipixels. The list owns a single contact.
local pitch <const> = 86
local viewport <const> = 2*pitch
local function abs(x) return x<0 and -x or x end
local function clamp(x,a,b) return x<a and a or x>b and b or x end
local p,v,target,limit=0,0,0,0
local count=0
local finger,x0,y0,origin,last_y,last_at,motion_at
local pressed,reduced=-1,false
local draw,activate

local function seek(y)
    finger=nil
    pressed=-1
    p=clamp(y,0,limit)
    target=p
    v=0
    ignite.schedule(0)
    draw()
end

local function hit(x,y)
    if x<0 or y<0 then return -1 end
    if y<56 then return x<58 and -2 or -1 end
    if y>=222 or x<8 or x>=272 then return -1 end
    local row=(p//1000+y-56)//pitch
    if row<0 then return -1 end
    if count<=2 then return row<count and row or -1 end
    local left=row*2
    return (x<140 or left+1==count) and left or left+1
end

local function touch(kind,x,y,id,at)
    if kind=='touch_cancel' or kind=='focus_lost' or kind=='suspend' then
        seek(p)
    elseif kind=='touch_down' and not finger then
        finger,x0,y0,origin=id,x,y,p
        last_y,last_at,motion_at=y,at,at
        pressed=hit(x,y)
        reduced=ignite.read('system.settings.read','reduce_motion')=='1'
        v=0
        ignite.schedule(0)
        draw()
    elseif finger==id then
        local tap=pressed~=-1 and abs(y-y0)+abs(x-x0)<=8 and hit(x,y)==pressed
        if kind=='touch_move' and not tap then
            pressed=-1
            if y0>=56 and limit>0 then
                p=origin-(y-y0)*1000
                if reduced then p=clamp(p,0,limit)
                elseif p<0 then p=p//5 elseif p>limit then p=limit+(p-limit)//5 end
                if at>last_at and y~=last_y then
                    v=(v+clamp((last_y-y)*1000000//(at-last_at),-1800000,1800000))//2
                    motion_at=at
                end
                last_at,last_y=at,y
            end
            draw()
        elseif kind=='touch_up' then
            finger=nil
            local index=pressed
            pressed=-1
            if tap then
                draw()
                if index==-2 then ignite.action('role','clock') else activate(index) end
            elseif reduced or limit==0 then
                seek(p)
            else
                if at-motion_at>80 then v=0 end
                target=clamp(p+v*180//1000,0,limit)
                ignite.schedule(24)
                draw()
            end
        end
    end
end

local function update(dt)
    -- Critically damped release. At most twelve steps even after a late frame.
    local remaining=clamp(dt,0,96)
    while remaining>0 do
        local step=remaining>8 and 8 or remaining
        remaining=remaining-step
        local a=(-246740*(p-target)-31416*v)//1000
        v=v+a*step//1000
        p=p+v*step//1000
    end
    if abs(p-target)<500 and abs(v)<5000 then seek(target) else draw() end
end
