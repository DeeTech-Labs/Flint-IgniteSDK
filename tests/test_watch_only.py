"""Exercise a package with distinct user clock, settings and launcher components."""
import hashlib
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from generated_paths import FACTORY_DIR, ROOT

sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project


with tempfile.TemporaryDirectory(dir=ROOT / "temp") as temp:
    root = Path(temp)
    factory = root / "factory"
    factory.mkdir()
    names = ["clock", "status", "theme", "locale", "locale-ru", "watchfaces"]
    if sys.argv[2] == "1":
        names.extend(["boot", "settings", "timer"])
    for name in names:
        shutil.copyfile(FACTORY_DIR / f"{name}.ignit", factory / f"{name}.ignit")
    components = []
    for name, role in (("face", "clock"), ("shell", "launcher"), ("prefs", "settings"),
                       ("app", "none")):
        components.append({
            "id": name, "type": "watchface" if role == "clock" else "app",
            "role": role, "capabilities": 1, "permissions": ["ui.render"],
            "budget": {"internal": 16384, "external": 0, "instructions": 4096},
            "ui": [{"kind": "rect", "w": 280, "h": 240},
                   {"kind": "text", "x": 30, "y": 80, "text": name}],
        })
    if sys.argv[2] == "1":
        (root / "face.lua").write_text("return {update = function() end}\n", encoding="utf-8")
        components[0].update(capabilities=65, logic={"language": "lua", "path": "face.lua"},
                             budget={"internal": 49152, "external": 0, "instructions": 4096})
    if "--foreground-role" in sys.argv:
        # A valid package whose second draw exceeds the first-frame budget.
        role = sys.argv[-1]
        components[3]["permissions"].append("ui.brightness")
        component = next(c for c in components if c["role"] == role)
        components.append(dict(component, id="broken",
                               budget=dict(internal=16384, external=0, instructions=1)))
    if "--safe-mode" in sys.argv:
        # Valid clock package, but the second drawing operation exceeds the frame budget.
        clock = dict(components[0], id="main", capabilities=1,
                     budget=dict(internal=16384, external=0, instructions=1))
        clock.pop("logic", None)
        (root / "bad-frame.ignit").write_bytes(compile_project({
            "id": "system.clock", "name": "Clock", "publisher": "deetech",
            "version": 1, "components": [clock]}, root))
        components[0]["permissions"].append("system.locale.read")
        components[0]["ui"][0]["color"] = "theme.background"
        components[0]["ui"][1]["text"] = "${locale:clock}"
        for name, values in (("locale", {"language_code": "ru", "clock": "CUSTOM"}),
                             ("theme", {"background": "ffff", "text": "0000"})):
            components.append(dict(id=name, type=name, role=name, values=values,
                                   capabilities=1, permissions=[],
                                   budget=dict(internal=24576, external=0, instructions=4096)))
    project = {"id": "test.roles", "publisher": "tests", "name": "Roles",
               "components": components}
    for version in (1, 2):
        project["version"] = version
        package = compile_project(project, root)
        (root / f"v{version}.ignit").write_bytes(package)
        (root / f"v{version}.sha256").write_text(hashlib.sha256(package).hexdigest())
    subprocess.run([sys.argv[1], root, factory, *sys.argv[3:]], check=True, timeout=25)
