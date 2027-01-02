from generated_paths import FACTORY_DIR
import json
import subprocess
import sys
import tempfile
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project


def time_probe(root):
    (root / "time.lua").write_text("""
local function read(key) return ignite.read('system.settings.read', key) end
local source, err = read('time_source')
local trace, started = '', false
local function append(mark)
    trace = trace .. mark
    ignite.value('result', trace)
end
ignite.schedule(0)
ignite.value('result',source or err)
return {
    event=function(kind, n)
        if kind == 'time_changed' and n == 0 then
            local current = read('time_source')
            append(current == 'rtc' and 'R' or current == 'companion' and 'C' or '?')
        elseif kind == 'press' then
            append('P')
            ignite.schedule(450)
            ignite.timer(1,450,false)
        elseif kind == 'release' then
            append('X')
            ignite.schedule(0)
        elseif kind == 'timer' then append('T') end
    end,
    update=function()
        if started then append('U') end
        started = true
    end
}
""", encoding="utf-8")
    (root / "quiet-time.lua").write_text("""
ignite.read('system.settings.read','hour_format')
ignite.read('system.locale.read','clock')
ignite.schedule(0)
ignite.value('result','idle')
return {update=function() end, event=function(kind)
    if kind == 'time_changed' or kind == 'preferences_changed' then
        ignite.value('result','unexpected')
    end
end}
""", encoding="utf-8")
    (root / "budget.lua").write_text("""
local function probe() return ignite.read('system.settings.read','time_source') end
probe()
ignite.read('system.settings.read','power_profile')
return {event=function(kind)
    if kind=='time_changed' then for i=1,9 do probe() end end
    if kind=='preferences_changed' then for i=1,8 do probe() end end
end, update=function(dt)
    if dt>0 then
        for i=1,15 do probe() end
        local _,err=probe()
        ignite.value('result',err)
    end
end}
""", encoding="utf-8")

    (root / "prefs.lua").write_text("""
local trace, released = '', false
local function append(mark)
    trace = trace .. mark
    ignite.value('result', trace)
end
local function read()
    local profile = ignite.read('system.settings.read','power_profile')
    local code = ignite.read('system.locale.read','language_code')
    return (profile or '-') .. '/' .. (code or '-')
end
ignite.schedule(0)
ignite.value('result', read())
return {update=function() end, event=function(kind,n)
    if kind == 'preferences_changed' and n == 0 then
        append('[' .. read() .. ']')
        if released then
            released = false
            append(ignite.action('role','settings'))
        end
    elseif kind == 'resume' then append(read())
    elseif kind == 'touch_down' then
        ignite.read('system.settings.read','time_source')
        ignite.timer(1,450,false)
        append('D')
    elseif kind == 'time_changed' then append('C')
    elseif kind == 'touch_up' then
        released = true
        append('U')
    elseif kind == 'timer' then append('T') end
end}
""", encoding="utf-8")

    (root / "contacts.lua").write_text("""
local active, trace = {}, ''
ignite.schedule(0)
return {update=function() end, event=function(kind,_,x,y,id)
    if kind == 'touch_down' then
        active[id] = true
        trace = trace .. 'D' .. id
    elseif kind == 'touch_cancel' then
        active[id] = nil
        trace = trace .. 'X' .. id
    elseif kind == 'touch_up' and active[id] then
        active[id] = nil
        trace = trace .. 'U' .. id
    elseif kind == 'press' then trace = trace .. 'P'
    else return end
    ignite.value('result', trace)
end}
""", encoding="utf-8")

    def component(name, path="time.lua", extra=()):
        return dict(id=name, type="app", app_api=1, capabilities=65,
                    permissions=["ui.render", "time.timer.create", *extra],
                    budget=dict(internal=49152, external=0, instructions=4096),
                    ui=[dict(kind="rect", w=280, h=240), dict(kind="text", text="${app.result}")],
                    logic=dict(language="lua", path=path))

    read = ["system.settings.read"]
    locale = ["system.locale.read"]
    both = component("both", "prefs.lua", [*read, *locale, "input.focused", "ui.navigation"])
    both["capabilities"] |= 2048 | 4096  # CapTouchEvents | CapInteractiveUi
    contacts = component("contacts", "contacts.lua", ["input.focused"])
    contacts["capabilities"] |= 2048
    project = dict(id="test.time", publisher="tests", name="Time", version=1,
                   components=[component("watch", extra=read), component("denied"),
                               component("quiet", "quiet-time.lua", [*read, *locale]),
                               component("hold", extra=[*read, "input.focused"]),
                               component("budget", "budget.lua", read),
                               component("profile", "prefs.lua", read),
                               component("language", "prefs.lua", locale), both, contacts])
    for name, values in [("english", {"language_code": "en"}), ("partial", {"clock": "Clock"})]:
        project["components"].append(dict(id=name, type="locale", role="locale", values=values,
                                          capabilities=1, permissions=[],
                                          budget=dict(internal=24576, external=0, instructions=4096)))
    (root / "time.ignit").write_bytes(compile_project(project, root))


with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    project = json.loads((ROOT / "examples/flappy-bird/project.json").read_text())
    (root / "main.lua").write_bytes((ROOT / "examples/flappy-bird/main.lua").read_bytes())
    (root / "game.ignit").write_bytes(compile_project(project,root))
    (root / "main.lua").write_text("return {update=function(dt) if dt>0 then while true do end end end}")
    project["components"][0]["permissions"] = ["ui.render"]
    (root / "fault.ignit").write_bytes(compile_project(project,root))
    (root / "main.lua").write_text("return {update=function() ignite.set(2,'x',10); ignite.value('score',7) end}")
    (root / "quiet.ignit").write_bytes(compile_project(project,root))
    project["id"] = "test.audio"
    app = project["components"][0]
    app.update(app_api=1, permissions=["ui.render", "audio.play"])
    app["ui"] = [app["ui"][0], {"kind": "text", "text": "${app.result}"}]
    project["components"].append({
        "id": "worker", "type": "service", "app_api": 1, "capabilities": 64,
        "budget": {"internal": 49152, "external": 0, "instructions": 4096},
        "permissions": ["app.background.execute", "audio.play", "audio.background"],
        "logic": {"language": "lua", "path": "worker.lua"},
    })
    (root / "main.lua").write_text("""
        ignite.schedule(0)
        return {update=function(dt)
            if dt == 1 or dt == 2 then
                ignite.value('result', ignite.beep(dt == 1 and 800 or 99, 100))
            end
        end}
    """)
    (root / "worker.lua").write_text("""
        return {event=function(kind)
            if kind == 'start' then ignite.beep(900, 100) end
        end}
    """)
    (root / "audio.ignit").write_bytes(compile_project(project, root))
    time_probe(root)
    subprocess.run([sys.argv[1],str(root / "store"),str(FACTORY_DIR),
                    str(root / "game.ignit"),str(root / "fault.ignit"),
                    str(root / "quiet.ignit"), str(root / "audio.ignit"), str(root / "time.ignit")],
                   check=True, timeout=5)
