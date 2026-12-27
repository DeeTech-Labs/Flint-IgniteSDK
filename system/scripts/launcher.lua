local top,focused,revision=-1,-1,-1
local targets={}
local function refresh()
    local current=ignite.read('packages.list','revision')
    if current==revision then return end
    revision=current
    count=ignite.read('packages.list','count') or 0
    ignite.value('count',count)
    limit=clamp((count+1)//2*pitch-viewport,0,64000)*1000
    ignite.set(ui.empty,'visible',count==0 and 1 or 0)
    ignite.set(ui.empty_hint,'visible',count==0 and 1 or 0)
    ignite.set(ui.track,'visible',limit>0 and 1 or 0)
    ignite.set(ui.thumb,'visible',limit>0 and 1 or 0)
    top,focused=-1,-1
    seek(p)
end

function draw()
    local y=p//1000
    local first=y<0 and 0 or y//pitch
    for i=0,5 do
        local index=first*2+i
        local row=56+(index//2)*pitch-y
        local visible=index<count and row<56+viewport and row+82>56
        local card,icon,name=ui['card'..i],ui['icon'..i],ui['name'..i]
        ignite.set(card,'visible',visible and 1 or 0)
        ignite.set(name,'visible',visible and 1 or 0)
        ignite.set(icon,'visible',visible and 1 or 0)
        if visible then
            ignite.set(card,'y',row)
            ignite.set(name,'y',row+54)
            ignite.set(icon,'y',row+5)
            ignite.set(card,'color',(pressed==index or focused==index) and 0xfffa or 0xfffb)
            if first~=top or not targets[i] then
                if i%2==0 then
                    local half=index+1==count and 66 or 0
                    ignite.set(card,'w',124+half*2)
                    ignite.set(icon,'x',50+half)
                    ignite.set(name,'x',17+half)
                end
                local label,id,err=ignite.catalog(index)
                ignite.value('row'..i,err==0 and label or '')
                ignite.set(icon,'catalog',index)
                targets[i]=err==0 and id or nil
            end
        else
            targets[i]=nil
        end
    end
    top=first
    ignite.set(ui.back_button,'color',pressed==-2 and 0xfffa or 0xfffb)
    if limit>0 then
        local h=clamp(132*viewport//(limit//1000+viewport),24,132)
        ignite.set(ui.thumb,'h',h)
        ignite.set(ui.thumb,'y',64+clamp(p,0,limit)*(132-h)//limit)
    end
end

function activate(index)
    local id=targets[index-top*2]
    if id then ignite.action('launch',id) end
end

refresh()
return {
    update=update,
    event=function(kind,value,x,y,id,at)
        if kind=='catalog_changed' or kind=='focus_gained' then
            refresh()
        elseif (kind=='rotate' or kind=='press') and count>0 then
            if focused<0 then focused=0 end
            if kind=='rotate' then focused=clamp(focused+value,0,count-1) end
            seek(focused//2*pitch*1000)
        elseif kind=='release' and focused>=0 then
            activate(focused)
        else
            if kind=='touch_down' or kind=='focus_lost' then focused=-1 end
            touch(kind,x,y,id,at)
        end
    end
}
