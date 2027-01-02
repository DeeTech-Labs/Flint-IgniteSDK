"""Exercise removal against a temporary mixed package and the real factory."""
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageChops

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
    ids = {
        "stable": "org.example.productivity.notebook.stable",
        "beta": "org.example.productivity.notebook.beta",
        "short": "org." + "i" * 24,
        "limit": "m" * 15,
        "one": "m" * 16,
        "three": "m" * 48,
        "wide": "w" * 64,
        "middle": "w" * 31 + "m" + "w" * 32,
        "alpha": "org.example.productivity.stable.notebook.client",
        "other": "org.example.productivity.beta.notebook.client",
    }
    for variant, package in ids.items():
        fixture = dict(project, id=package, components=[dict(app, id="lists")])
        (root / f"{variant}.ignit").write_bytes(compile_project(fixture, root))
    subprocess.run([runner, directory, factory, previews, *ids], check=True, timeout=45)


def compare(locale, page, first, second, box):
    def crop(variant):
        with Image.open(Path(previews) / f"{locale}-{variant}-{page}.ppm") as image:
            return image.crop(box)

    assert ImageChops.difference(crop(first), crop(second)).getbbox(), (locale, page, first)


for locale in ("ru", "en"):
    for page, top in (("card", 76), ("result", 84)):
        compare(locale, page, "stable", "beta", (20, top, 260, top + 22))
    # Only one character differs between wide and middle. It must survive rendering.
    for first, second in (("stable", "beta"), ("wide", "middle"), ("alpha", "other")):
        compare(locale, "confirm", first, second, (10, 24, 270, 108))
