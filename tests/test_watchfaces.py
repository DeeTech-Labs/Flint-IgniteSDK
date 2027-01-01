"""Validate the generated watchfaces and exercise real installation and painting in Core."""
import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from PIL import Image, ImageChops

from generated_paths import EXAMPLES_DIR, FACTORY_DIR, ROOT

sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project
from ignite import validate

VALIDATOR, RENDERER, PREVIEWS = map(Path, sys.argv[1:4])
del sys.argv[1:4]
WITHOUT_LUA = "--without-lua" in sys.argv
if WITHOUT_LUA:
    sys.argv.remove("--without-lua")
FACES = ("ember", "mono", "terminal", "essential", "midnight", "dusk", "pulse", "dashboard", "classic", "orbit")
SCRIPTED = {"classic", "orbit"}


class Watchfaces(unittest.TestCase):
    def test_collection(self):
        projects = {p.parent.name.removeprefix("face-"): p
                    for p in (ROOT / "examples").glob("face-*/project.json")}
        self.assertEqual(set(projects), set(FACES))
        # The documentation gallery doubles as the pixel reference for the collection test.
        with Image.open(ROOT / "docs/watchfaces.png") as gallery:
            self.assertEqual(gallery.size, (5 * 280, 2 * 240))
            self.check_packages(projects, gallery)

    def check_packages(self, projects, gallery):
        for index, name in enumerate(FACES):
            with self.subTest(name=name):
                source = projects[name]
                project = json.loads(source.read_text(encoding="utf-8"))
                package = EXAMPLES_DIR / source.parent.name / "sample.ignit"
                self.assertEqual(package.read_bytes(), compile_project(project, source.parent))
                scripted = name in SCRIPTED
                if WITHOUT_LUA and scripted:
                    continue
                report = validate(package, VALIDATOR)
                self.assertEqual(report["id"], "flint.face." + name)
                self.assertEqual(report["components"], [{"id": "main", "type": 2}])
                self.assertTrue(report["runtime_compatible"])
                self.assertLessEqual(report["package_bytes"], (60 if scripted else 25 if name == "dusk" else 1) * 1024)
                self.assertEqual(report["required_capabilities"], 195 if scripted else 3 if name == "dusk" else 1)
                permissions = {"ui.render", "time.read"}
                if scripted:
                    permissions.update(("ui.resources", "time.timer.create", "system.settings.read"))
                if name == "dusk":
                    permissions.add("ui.resources")
                if name == "dashboard":
                    permissions.update(("system.info", "system.settings.read", "system.locale.read"))
                self.assertCountEqual(report["permissions"],
                                      [{"id": key, "scope": ""} for key in permissions])
                budget = report["declared_budget"]
                self.assertEqual(budget["internal_bytes"], 49152 if scripted else 16384)
                self.assertEqual(budget["external_bytes"], 0)
                self.assertLessEqual(budget["instructions"], 4096 if scripted else 32)
                nodes = project["components"][0]["ui"]
                labels = [node["text"] for node in nodes if node["kind"] == "text"]
                self.assertIn("${time.read}", labels)
                if name == "dashboard":
                    for field in ("system.info", "locale:language_code", "locale:offset",
                                  "settings:utc_offset"):
                        self.assertIn("${" + field + "}", labels)
                if name == "essential":
                    self.assertEqual(len(nodes), 2)
                else:
                    self.assertIn("${time.date}", labels)
                self.assertLessEqual(len(nodes) + sum(s.count("${") for s in labels),
                                     budget["instructions"])
                x, y = index % 5 * 280, index // 5 * 240
                self.check_frames(name, package, report["id"], gallery.crop((x, y, x + 280, y + 240)))

    def check_frames(self, name, package, package_id, reference):
        output = PREVIEWS / name
        output.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT / "temp") as directory:
            factory = FACTORY_DIR
            if WITHOUT_LUA:
                # Installation validates the entire factory catalog, including unrelated Lua apps.
                # Give the Lua-free host only the generated declarative providers used here.
                factory = Path(directory) / "factory"
                factory.mkdir()
                for provider in ("clock", "locale", "locale-ru", "theme"):
                    shutil.copyfile(FACTORY_DIR / f"{provider}.ignit", factory / f"{provider}.ignit")
            subprocess.run([RENDERER, Path(directory) / "store", factory, package,
                            output, package_id], check=True, timeout=20)
        with (Image.open(output / "gallery.ppm") as display,
              Image.open(output / "before.ppm") as before, Image.open(output / "after.ppm") as after,
              Image.open(output / "unset-en.ppm") as en, Image.open(output / "unset-ru.ppm") as ru):
            self.assertEqual(before.size, (280, 240))
            self.assertIsNone(ImageChops.difference(display, reference).getbbox(),
                              f"{name} does not match docs/watchfaces.png")
            self.assertIsNotNone(ImageChops.difference(before, after).getbbox())
            self.assertEqual(ImageChops.difference(en, ru).getbbox() is None, name == "essential")
            self.assertIsNotNone(ImageChops.difference(before, ru).getbbox())


if __name__ == "__main__":
    unittest.main()
