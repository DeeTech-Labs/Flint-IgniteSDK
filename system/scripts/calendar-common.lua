-- Local dates use YYYYMMDD. Events keep their wall time across offset changes.
local set, value = ignite.set, ignite.value
local ru = ignite.read('system.locale.read','language_code') == 'ru'
local bg <const>, text <const>, accent <const>, surface <const>, pressed <const>, muted <const> = 0xfffd,0xfffc,0xfffe,0xfffb,0xfffa,0xfff9

local pointer,held,x0,y0
local function setting(key) return ignite.read('system.settings.read',key) end
local function read(key) return setting('calendar.' .. key) end
