local set=ignite.set
local top,focused,revision=-1,-1,-1
local targets={}
local armed=false
local function refresh(start,selection)
    local current=ignite.read('packages.list','revision')
    if current==revision then return end
    revision=current
    count=ignite.read('packages.list','count') or 0
    limit=clamp(count-4,0,1142)*step
    set(ui.empty,'visible',count==0 and 1 or 0)
    set(ui.empty_hint,'visible',count==0 and 1 or 0)
    set(ui.track,'visible',limit>0 and 1 or 0)
    set(ui.thumb,'visible',limit>0 and 1 or 0)
    top,focused,armed=-1,selection or -1,false
    seek((start or 0)*step)
end

function draw()
    local y=p//1000
    local first=y<0 and 0 or y//pitch
    ignite.value('first',snap(p)//step)
    ignite.value('focus',focused)
    local selected=pressed>=0 and pressed or focused
    set(ui.highlight,'visible',selected>=0 and 1 or 0)
    if selected>=0 then set(ui.highlight,'y',10+selected*pitch-y) end
    for i=0,4 do
        local index=first+i
        local row=8+index*pitch-y
        local visible=index<count and row<232 and row+pitch>8 and 1 or 0
        local icon,name,line=ui['icon'..i],ui['name'..i],ui['divider'..i]
        set(icon,'visible',visible)
        set(name,'visible',visible)
        set(line,'visible',visible==1 and index+1<count and 1 or 0)
        if visible==1 then
            set(icon,'y',row+4)
            set(name,'y',row+17)
            set(line,'y',row+55)
            if first~=top or not targets[i] then
                local label,id,err=ignite.catalog(index)
                ignite.value('row'..i,err==0 and label or '')
                set(icon,'catalog',index)
                targets[i]=err==0 and id or nil
            end
        else
            targets[i]=nil
        end
    end
    top=first
    if limit>0 then
        local h=clamp(154*4//count,20,154)
        set(ui.thumb,'h',h)
        set(ui.thumb,'y',43+clamp(p,0,limit)*(154-h)//limit)
    end
end

function activate(index)
    if ignite.read('packages.list','revision')~=revision then refresh() return end
    local id=targets[index-top]
    if id then ignite.action('launch',id) end
end

refresh(...)
return {
    update=update,
    event=function(kind,value,x,y,id,at)
        if kind=='catalog_changed' or kind=='focus_gained' then
            refresh()
        elseif (kind=='rotate' or kind=='press') and count>0 then
            armed=kind=='press'
            if focused<0 then focused=top end
            if kind=='rotate' then focused=clamp(focused+value,0,count-1) end
            seek(clamp(p,(focused-3)*step,focused*step))
        elseif kind=='release' and armed then
            armed=false
            activate(focused)
        else
            if kind=='touch_down' or kind=='focus_lost' then focused,armed=-1,false end
            touch(kind,x,y,id,at)
        end
    end
}
