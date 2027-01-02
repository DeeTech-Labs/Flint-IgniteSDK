from generated_paths import FACTORY_DIR
import json
import subprocess
import sys
import tempfile
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project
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
    subprocess.run([sys.argv[1],str(root / "store"),str(FACTORY_DIR),
                    str(root / "game.ignit"),str(root / "fault.ignit"),
                    str(root / "quiet.ignit"), str(root / "audio.ignit")],
                   check=True, timeout=5)
