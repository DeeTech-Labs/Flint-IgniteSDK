-- Two named anchors keep the Lua compiler within 30 KiB. The highlight precedes
-- the first icon. The track precedes the thumb, followed by both empty labels.
local set=ignite.set
local top,focus,revision=-1,-1,-1
local targets={}
local armed=false
local function refresh(first,selected)
    local current=ignite.read('packages.list','revision')
    if current==revision then return end
    revision=current
    count=ignite.read('packages.list','count') or 0
    limit=clamp(count-4,0,1142)*step
    set(ui.thumb+1,'visible',count==0 and 1 or 0)
    set(ui.thumb+2,'visible',count==0 and 1 or 0)
    set(ui.thumb-1,'visible',limit>0 and 1 or 0)
    set(ui.thumb,'visible',limit>0 and 1 or 0)
    top,focus,armed=-1,selected or -1,false
    seek((first or 0)*step)
end

function draw()
    local y=p//1000
    local first=y<0 and 0 or y//pitch
    ignite.value('first',snap(p)//step)
    ignite.value('focus',focus)
    local selected=pressed>=0 and pressed or focus
    set(ui.icon-1,'visible',selected>=0 and 1 or 0)
    if selected>=0 then set(ui.icon-1,'y',10+selected*pitch-y) end
    for i=0,4 do
        local index=first+i
        local row=8+index*pitch-y
        local visible=index<count and row<232 and row+pitch>8 and 1 or 0
        -- Each row in launcher.json repeats these three consecutive nodes.
        local icon=ui.icon+i*3
        local name,divider=icon+1,icon+2
        set(icon,'visible',visible)
        set(name,'visible',visible)
        set(divider,'visible',visible==1 and index+1<count and 1 or 0)
        if visible==1 then
            set(icon,'y',row+4)
            set(name,'y',row+17)
            set(divider,'y',row+55)
            if first~=top or not targets[i] then
                local label,id=ignite.catalog(index)
                ignite.value('row'..i,label or '')
                set(icon,'catalog',index)
                targets[i]=id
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

function activate(index,held)
    if ignite.read('packages.list','revision')~=revision then refresh() return end
    local id=targets[index-top]
    if id then ignite.action(held and 'about' or 'launch',id) end
end

refresh(...)
return {
    update=update,
    event=function(kind,value,x,y,id,at,...)
        if kind=='catalog_changed' or kind=='focus_gained' then
            refresh()
        elseif (kind=='rotate' or kind=='press') and count>0 then
            armed=kind=='press'
            if focus<0 then focus=top end
            if kind=='rotate' then focus=clamp(focus+value,0,count-1) end
            seek(clamp(p,(focus-3)*step,focus*step))
        elseif kind=='release' and armed then
            armed=false
            activate(focus)
        else
            if kind=='touch_down' or kind=='focus_lost' then focus,armed=-1,false end
            touch(kind,x,y,id,at,...)
        end
    end
}
