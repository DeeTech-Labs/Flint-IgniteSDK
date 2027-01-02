"""Exercise removal against a temporary mixed package and the real factory."""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project

runner, factory, previews = sys.argv[1:]
with tempfile.TemporaryDirectory(dir=ROOT / "temp") as directory:
    root = Path(directory)
    (root / "worker.lua").write_text("ignite.schedule(0); return {update=function() end}")
    app = dict(type="app", permissions=["ui.render"], capabilities=1,
               budget=dict(internal=24576, external=0, instructions=4096),
               ui=[dict(kind="rect", w=280, h=240)])
    worker = dict(id="worker", type="service", app_api=1, sensor_api=1, ipc_api=1,
                  capabilities=64, budget=dict(internal=49152, external=0, instructions=4096),
                  permissions=["app.background.execute", "time.timer.create"],
                  logic=dict(language="lua", path="worker.lua"))
    project = dict(id="demo.notes", name="Notebook", publisher="studio", version=1,
                   components=[dict(app, id="notes"), dict(app, id="lists"),
                               dict(app, id="face", type="watchface", role="clock"), worker])
    for version in (1, 2):
        project["version"] = version
        (root / f"{version}.ignit").write_bytes(compile_project(project, root))
    subprocess.run([runner, directory, factory, previews], check=True, timeout=30)
