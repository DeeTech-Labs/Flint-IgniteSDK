"""Run separate launcher scenarios with private, writable copies of the generated factory."""
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from generated_paths import FACTORY_DIR, ROOT

sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project

runner, scenario, image = sys.argv[1:]
if scenario not in ("icons", "details"):
    raise ValueError(scenario)
output = Path(image)
output.parent.mkdir(parents=True, exist_ok=True)

with tempfile.TemporaryDirectory(dir=ROOT / "temp") as directory:
    root = Path(directory)
    factory = root / "factory"
    shutil.copytree(FACTORY_DIR, factory)
    for name, appearance, mode in (("dark", "dark", "normal"), ("light", "light", "normal"),
                                   ("themed", "light", "themed")):
        theme = json.loads((ROOT / "system/theme.json").read_text(encoding="utf-8"))
        theme["id"] = "test.theme-" + name
        theme["components"][0]["id"] = "main"
        theme["components"][0]["values"].update(appearance=appearance, icons=mode)
        (factory / f"theme-{name}.ignit").write_bytes(compile_project(theme, root))

    app = dict(type="app", permissions=["ui.render"], capabilities=1,
               budget=dict(internal=24576, external=0, instructions=4096),
               ui=[dict(kind="rect", w=280, h=240)])
    # Keep the same 120 long targets in both scenarios. Only the icon tests need
    # to decode real icon resources each time the catalog is scanned.
    icons = ROOT / "examples/icons"
    if scenario == "icons":
        project = json.loads((icons / "project.json").read_text(encoding="utf-8"))
        project["components"][0]["id"] = "c" * 64
    else:
        project = dict(publisher="deetech", version=1, components=[dict(app, id="c" * 64)])
    names = ["Ш" * 48, "W" * 96, "時計" * 16, "🕐" * 24, "i" * 96, "А" * 48]
    for index in range(120):
        project["id"] = f"app.{index:03d}." + "x" * 56
        project["name"] = names[index % len(names)]
        (factory / f"app-{index:03d}.ignit").write_bytes(compile_project(project, icons))

    for package, label in [("test.clock", "時計"), ("test.spaces", "   ")]:
        item = dict(id=package, publisher="studio", name=label, version=1,
                    components=[dict(app, id="main")])
        (factory / (package + ".ignit")).write_bytes(compile_project(item, root))
    if scenario == "details":
        # Small catalogs on either side of the scrollbar threshold. Keep the IDs
        # short so About can be checked against the complete target on any filesystem.
        small = root / "small"
        small.mkdir()
        for name in ("boot", "clock", "launcher", "locale", "operations", "status", "theme", "theme-dark"):
            shutil.copy(factory / f"{name}.ignit", small)
        for index in range(5):
            item = dict(id=f"row.{index}", publisher="studio", name=f"Row {index}", version=1,
                        components=[dict(app, id="main")])
            (small / f"row-{index}.ignit").write_bytes(compile_project(item, root))
            if index >= 3:
                subprocess.run([runner, str(root / f"store-{index}"), str(small), str(output),
                                f"indicator-{index + 1}"], check=True, timeout=30)

        mixed = dict(id="sample.notes", publisher="studio", name="Notebook", version=2147483649,
                     components=[dict(app, id="notes"), dict(app, id="lists"),
                                 dict(app, id="face", type="watchface", role="clock")])
        (root / "mixed.ignit").write_bytes(compile_project(mixed, root))

    subprocess.run([runner, str(root / "store"), str(factory), str(output), scenario],
                   check=True, timeout=30)
