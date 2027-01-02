-- Local event records keep their civil date and minutes independently of presentation.
local function two(n) return (n<10 and '0' or '') .. n end
local selected = read('selection')
local twelve = setting('hour_format') == '12'
local function clock(m)
    local h = m//60
    if twelve then
        return (1+(h+11)%12) .. ':' .. two(m%60) .. (h<12 and ' AM' or ' PM')
    end
    return two(h) .. ':' .. two(m%60)
end
local function heading()
    local d,m,y = two(selected%100),two(selected//100%100),selected//10000
    local format = setting('date_format')
    if format == 'ymd' then return y .. '-' .. m .. '-' .. d end
    if format == 'mdy' then return m .. '/' .. d .. '/' .. y end
    return d .. '.' .. m .. '.' .. y
end
