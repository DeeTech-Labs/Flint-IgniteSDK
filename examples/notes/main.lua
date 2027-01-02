set,put=ignite.set,ignite.value
ru=ignite.read('system.locale.read','language_code')=='ru'
notes={}

-- The sandbox has no string library. Keep editable prefixes, never cut UTF-8 bytes.
letters=(function() return {' ',0,1,2,3,4,5,6,7,8,9,
 'A','B','C','D','E','F','G','H','I','J','K','L','M','N','O','P','Q','R','S','T','U','V','W','X','Y','Z',
 'Ё','А','Б','В','Г','Д','Е','Ж','З','И','Й','К','Л','М','Н','О','П','Р','С','Т','У','Ф','Х','Ц','Ч','Ш','Щ','Ъ','Ы','Ь','Э','Ю','Я'}
end)()
for i=2,11 do letters[i]=letters[i]..'' end

-- Only source_unavailable (7) denotes a free slot. False keeps a failed read locked.
function read(i)
    local v,e=ignite.storage_get('n'..i)
    if e==7 then return nil end
    if e==0 and #v>0 and #v<=28 then return v end
    return false
end

function key(i)
    if i==10 then return offset<12 and 'EN' or offset<38 and 'РУ' or '123' end
    if i==11 then return offset<12 and '0' or '→' end
    if i==12 then return '←' end
    if offset<38 and offset+i-1>=38 then return end
    return letters[offset+i-1]
end

function caption(keys)
    if keys then
        for i=1,12 do
            local c=key(i)
            set(3+i*2,'visible',c and 1 or 0)
            put('k'..i,c or '')
        end
    end
    -- Positive indices keep raw prefixes. Negative ones add a display-only
    -- break after seven characters so word wrapping can't hide the tail.
    put('title',#draft>9 and draft[-#draft] or #draft>0 and draft[#draft]
        or (ru and 'Введите текст' or 'Enter text'))
    put('k13',#draft==14 and '14/14' or ru and 'Пробел' or 'Space')
    put('k14',#draft>0 and (ru and 'Сохранить' or 'Save') or '')
end

-- Four list rows reuse the first four key pairs. Other keys stay in place.
-- 0 list, 1 reader, 2 editor, 3 removal.
function show(p)
    page=p
    for n=5,28 do set(n,'visible',p==2 and 1 or 0) end
    for i=1,4 do
        local box=3+i*2
        local x=p==0 and 14 or 14+(i-1)*64
        local y=p==0 and 56+(i-1)*43 or 56
        set(box,'x',x)
        set(box,'y',y)
        set(box,'w',p==0 and 252 or 60)
        set(box+1,'x',p==0 and 26 or x-84)
        set(box+1,'y',y+8)
    end
    set(4,'y',p==2 and 8 or 18)
    set(30,'y',p==3 and 143 or 193)
    set(31,'visible',(p==1 or p==3) and 1 or 0)
    if p==0 then
        rows={}
        local free
        for i=1,4 do
            notes[i]=read(i)
            if notes[i]~=nil then rows[#rows+1]=i
            elseif not free then free=i end
        end
        rows[#rows+1]=free
        put('title',ru and 'Заметки' or 'Notes')
        put('k13','')
        put('k14','')
        for i=1,#rows do
            local s=notes[rows[i]]
            put('k'..i,s==false and (ru and 'Сбой чтения' or 'Read failed')
                or s or (ru and '+ Добавить' or '+ New note'))
            set(3+i*2,'visible',1)
            set(4+i*2,'visible',1)
        end
    elseif p==2 then
        offset=ru and 38 or 12
        caption(true)
    else
        put('title',p==1 and (ru and 'Заметка' or 'Note') or (ru and 'Удалить?' or 'Delete note?'))
        put('body',notes[slot])
        put('k13',p==1 and (ru and 'Удалить' or 'Delete') or (ru and 'Отмена' or 'Cancel'))
        put('k14',p==1 and (ru and 'Изменить' or 'Edit') or (ru and 'Удалить' or 'Delete'))
    end
end

function tap(i)
    if i==0 then
        if page==0 then ignite.action('role','launcher')
        else show((page==3 or page==2 and notes[slot]) and 1 or 0) end
    elseif page==0 then
        slot=rows[i]
        if notes[slot] then show(1) else draft={[0]=''} show(2) end
    elseif page==1 then
        local s=notes[slot]
        draft={[0]=''}
        -- Both actions require a complete, exact reconstruction. A failed
        -- search (including incompatible collation) must never allow removal.
        while #draft<14 and draft[#draft]~=s do
            local a,b=1,#letters
            while a<b do
                local m=(a+b+1)//2
                if draft[#draft]..letters[m]<=s then a=m else b=m-1 end
            end
            local i=#draft
            draft[i+1]=draft[i]..letters[a]
            draft[-i-1]=draft[-i]..(i==7 and '\n' or '')..letters[a]
        end
        if draft[#draft]==s and draft[1]~=' ' then show(i==13 and 3 or 2)
        else put('title',ru and 'Сбой чтения' or 'Read failed') end
    elseif page==3 and i==13 then show(1)
    elseif i==14 then
        local err
        -- Reject a stale editor or confirmation even after storage recovers.
        if read(slot)==notes[slot] then
            if page==3 then err=ignite.storage_delete('n'..slot)
            else err=ignite.storage_set('n'..slot,draft[#draft]) end
        end
        if err==0 then show(0)
        elseif page==2 then put('k14',ru and 'Повторить' or 'Retry')
        else put('title',ru and 'Сбой записи' or 'Write failed') end
    elseif i==10 or i==11 and offset>=12 then
        if i==10 then offset=offset<12 and 12 or offset<38 and 38 or 3
        else
            offset=offset+9
            if offset==39 then offset=12 elseif offset>70 then offset=38 end
        end
        caption(true)
    else
        if i==12 then draft[#draft]=nil
        else
            local n,c=#draft,i==13 and ' ' or key(i)
            draft[n+1]=draft[n]..c
            draft[-n-1]=draft[-n]..(n==7 and '\n' or '')..c
        end
        caption()
    end
end

function hit(x,y)
    if x<0 or y<0 or y>=230 then return end
    if x<58 and y<54 then return 0 end
    if x<14 or x>=266 or y<56 then return end
    if page==0 then
        local i=1+(y-56)//43
        if rows[i] and (y-56)%43<38 and notes[rows[i]]~=false then return i end
    elseif x<136 and y>=182 then
        if page~=2 or #draft>0 and #draft<14 then return 13 end
    elseif x>=144 and page==3 then
        if y>=132 and y<180 then return 14 end
    elseif y>=182 then
        if x>=144 and (page~=2 or #draft>0) then return 14 end
    elseif page==2 and (x-14)%64<60 and (y-56)%42<38 then
        local i=1+(x-14)//64+(y-56)//42*4
        if #draft==14 and i~=12 then return end
        if key(i) and (i~=12 or #draft>0) then return i end
    end
end

function paint(active)
    if held then
        if held<13 then set(held==0 and 2 or held*2+3,'color',active and 0xfffa or 0xfffb)
        else set(held+16,'color',active and 0xfff9 or held==13 and 0xfffc or 0xfffe) end
    end
end

function event(k,_,x,y,id,_,l,t,r,b,h,m,v,n)
    if k=='touch_down' and not pointer then
        pointer,held,sx,sy=id,hit(x,y),x,y
        paint(true)
    elseif (k=='touch_move' or k=='touch_up') and pointer==id then
        -- Include excursions hidden by coalesced movement and limit Manhattan travel.
        if held and (not l or hit(l,t)~=held or hit(r,b)~=held
            or h<sx+sy-8 or m<sx-sy-8 or v>sx+sy+8 or n>sx-sy+8) then
            paint(false)
            held=nil
        end
        if k=='touch_up' then
            local i=held
            paint(false)
            held,pointer=nil,nil
            if i then tap(i) end
        end
    elseif k=='touch_cancel' or k=='focus_lost' or k=='suspend' then
        paint(false)
        pointer,held=nil,nil
    end
end
ignite.schedule(0)
show(0)
return {event=event,update=function() end}
