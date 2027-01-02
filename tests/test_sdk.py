"""End-to-end SDK tests against the production portable validator."""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VALIDATOR = Path(sys.argv.pop(1)).resolve()
RUNNER = VALIDATOR.with_name("ignite-run" + VALIDATOR.suffix)
WITHOUT_LUA = "--without-lua" in sys.argv
if WITHOUT_LUA:
    sys.argv.remove("--without-lua")
sys.path.insert(0, str(ROOT / "tools"))
from build_package import build
from compile_ignite import compile_project


def row_colors(pixels, first, end):
    rows = pixels[first * 280 * 3:end * 280 * 3]
    return set(zip(rows[::3], rows[1::3], rows[2::3]))


class SDKTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="ignite sdk ")
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name)
        self.source = self.root / "project.json"
        self.output = self.root / "app.ignit"
        self.project = json.loads((ROOT / "examples/pc-monitor/project.json").read_text())

    def cli(self, *args, success=True, env=None):
        result = subprocess.run([sys.executable, str(ROOT / "tools/ignite.py"), *map(str, args)],
                                capture_output=True, text=True, encoding="utf-8", cwd=self.root, env=env)
        self.assertEqual(result.returncode == 0, success, result.stdout + result.stderr)
        return result

    def compile(self, success=True):
        self.source.write_text(json.dumps(self.project))
        return self.cli("build", self.source, self.output, "--validator", VALIDATOR, success=success)

    def preview(self, *args):
        image = self.root / "preview.ppm"
        result = self.cli("run", self.output, "--runner", RUNNER, "--image", image, *args)
        report = json.loads(result.stdout)
        header = b"P6\n280 240\n255\n"
        data = image.read_bytes()
        self.assertTrue(data.startswith(header))
        pixels = data[len(header):]
        self.assertEqual(len(pixels), 280 * 240 * 3)
        # Recover each RGB565 word from the PPM and verify the renderer's byte order.
        digest = 2166136261
        for red, green, blue in zip(pixels[::3], pixels[1::3], pixels[2::3]):
            word = (red >> 3) << 11 | (green >> 2) << 5 | (blue >> 3)
            digest = ((digest ^ (word >> 8)) * 16777619) & 0xffffffff
            digest = ((digest ^ (word & 255)) * 16777619) & 0xffffffff
        self.assertEqual(report["pixel_hash"], digest)
        return report, pixels

    @unittest.skipIf(WITHOUT_LUA, "requires Lua")
    def test_passive_preview_and_explicit_presses(self):
        options = ("--locale", "ru", "--time", "10:09:32", "--frames", "1")
        for name in ("face-classic", "face-orbit", "counter"):
            with self.subTest(example=name):
                source = ROOT / "examples" / name / "project.json"
                self.output.write_bytes(compile_project(json.loads(source.read_text(encoding="utf-8")),
                                                        source.parent))
                passive = self.preview(*options, "--press-every", "0")
                self.assertEqual(self.preview(*options)[0], passive[0])
                if name == "counter":
                    self.assertNotEqual(self.preview(*options, "--press-every", "24")[0]["pixel_hash"],
                                        passive[0]["pixel_hash"])
                else:
                    image = self.root / "preview.ppm"
                    result = self.cli("run", self.output, "--runner", RUNNER, "--image", image,
                                      *options, "--press-every", "1", success=False)
                    self.assertIn("input.focused", result.stderr)
                    self.assertIn("frame 0", result.stderr)
                    self.assertEqual(image.read_bytes(), b"P6\n280 240\n255\n" + passive[1])

    def test_declarative_preview_rejects_explicit_presses(self):
        self.compile()
        image = self.root / "preview.ppm"
        result = self.cli("run", self.output, "--runner", RUNNER, "--image", image,
                          "--press-every", "1", success=False)
        self.assertIn("requires a Lua component", result.stderr)
        self.assertFalse(image.exists())

    def test_init_build_check_run(self):
        directory = self.root / "new project"
        self.cli("init", directory, "--id", "demo.clock", "--publisher", "demo")
        result = self.cli("build", directory / "project.json", self.output, "--validator", VALIDATOR)
        report = json.loads(result.stdout)
        self.assertEqual(report["id"], "demo.clock")
        self.assertFalse(report["device_fit_verified"])
        self.assertFalse(report["publisher_verified"])
        checked = self.cli("check", self.output, "--validator", VALIDATOR)
        self.assertEqual(report, json.loads(checked.stdout))
        preview, pixels = self.preview()
        self.assertEqual(preview["lua_peak_bytes"], 0)
        self.assertEqual(preview["background_simulation"], not WITHOUT_LUA)
        self.assertEqual(preview["background_max_services"], 0 if WITHOUT_LUA else 2)
        self.assertEqual(preview["pixel_hash"], 2110121928)
        self.assertEqual((preview, pixels), self.preview("--locale", "en", "--time", "10:09:00"))
        row = 280 * 3
        self.assertEqual(pixels[:3], bytes((16, 16, 16)))
        self.assertIn((139, 230, 238), row_colors(pixels, 0, 70))
        self.assertIn((246, 246, 255), row_colors(pixels, 70, 175))
        self.assertIn((164, 165, 180), row_colors(pixels, 175, 240))
        _, localized = self.preview("--locale", "ru")
        self.assertNotEqual(localized[:70 * row], pixels[:70 * row])
        self.assertEqual(localized[70 * row:], pixels[70 * row:])
        _, later = self.preview("--time", "12:34")
        self.assertNotEqual(later[70 * row:175 * row], pixels[70 * row:175 * row])
        self.assertEqual(later[175 * row:], pixels[175 * row:])
        self.cli("init", directory, "--id", "demo.clock", "--publisher", "demo", success=False)

    def test_declarative_scenario_clock_rollover_and_storage(self):
        directory = self.root / "clock"
        self.cli("init", directory, "--id", "demo.clock", "--publisher", "demo")
        self.cli("build", directory / "project.json", self.output, "--validator", VALIDATOR)
        script = self.root / "scenario.json"
        script.write_text(json.dumps({"steps": [
            {"op": "expect_text", "text": "Часы"},
            {"op": "expect_text", "text": "23:59"},
            {"op": "advance", "ms": 1000}, {"op": "restart"}, {"op": "reboot"},
            {"op": "expect_text", "text": "00:00"},
            {"op": "expect_text", "text": "02.01.2025"}]}))
        store = self.root / "store"
        args = ("--scenario", script, "--storage", store, "--locale", "ru", "--time", "23:59:59")
        self.assertEqual(self.preview(*args), self.preview(*args))
        self.assertEqual(list(store.iterdir()), [store / ".ignite-simulator"])
        self.assertFalse((store / ".ignite-simulator/epoch").exists())
        self.cli("run", self.output, "--runner", RUNNER, *args, "--image",
                 store / ".ignite-simulator/preview.ppm", success=False)
        self.assertFalse((store / ".ignite-simulator/preview.ppm").exists())

    def test_declarative_app_component_and_resource_font(self):
        shutil.copyfile(ROOT / "tests/assets/Lato-Regular.ttf", self.root / "font.ttf")
        self.project["resources"] = [{"id": 20, "format": "font", "path": "font.ttf",
                                      "characters": "AB", "size": 40}]
        self.project["components"].append({
            "id": "custom", "type": "app", "capabilities": 3,
            "budget": {"internal": 24576, "external": 0, "instructions": 4096},
            "permissions": ["ui.render", "ui.resources"],
            "ui": [{"kind": "rect", "w": 280, "h": 240, "color": "#0000ff"},
                   {"kind": "text", "x": 10, "y": 100, "font": 20, "text": "AB",
                    "color": "#ff0000"}]})
        self.compile()
        _, default = self.preview()
        _, custom = self.preview("--component", "custom")
        self.assertNotEqual(default, custom)
        self.assertEqual(custom[:3], b"\x00\x00\xff")
        # A 40 px atlas paints above the built-in body font's fallback glyph.
        self.assertIn((255, 0, 0), row_colors(custom, 68, 80))

    @unittest.skipIf(WITHOUT_LUA, "requires Lua")
    def test_mixed_package_prefers_script_unless_component_selected(self):
        (self.root / "main.lua").write_text("return {update=function() end}")
        self.project["components"].append(dict(self.project["components"][0],
            id="script", capabilities=65,
            budget={"internal": 49152, "external": 0, "instructions": 4096},
            logic={"language": "lua", "path": "main.lua"}))
        self.compile()
        scripted, _ = self.preview("--press-every", "0")
        self.assertGreater(scripted["lua_peak_bytes"], 0)
        declarative, _ = self.preview("--component", "main")
        self.assertEqual(declarative["lua_peak_bytes"], 0)

    def test_preview_rejects_bad_options_before_writing(self):
        self.compile()
        image = self.root / "preview.ppm"
        image.write_bytes(b"keep")
        for args in [("--time", value) for value in ("1:00", "24:00", "12:60", "23:59:60",
                                                      "10:00:0", "10:00Z", "+1:01")] + [
                ("--locale", "fr"), ("--component", "../clock"), ("--component", "missing")]:
            with self.subTest(args=args):
                self.cli("run", self.output, "--runner", RUNNER, "--image", image, *args,
                         success=False)
                native = subprocess.run([RUNNER, self.output, "1", "0", image, *args],
                                        capture_output=True, timeout=10)
                self.assertNotEqual(native.returncode, 0)
                self.assertEqual(image.read_bytes(), b"keep")

    def test_preview_protects_factory_and_hard_links(self):
        self.compile()
        script = self.root / "scenario.json"
        script.write_text(json.dumps({"steps": [{"op": "advance", "ms": 33}]}))
        factory = self.root / "factory"
        factory.mkdir()
        existing = factory / "existing.ppm"
        existing.write_bytes(b"keep")
        alias = self.root / "alias.ppm"
        alias.hardlink_to(existing)
        for image in (self.output, script, factory / "new.ppm", alias):
            self.cli("run", self.output, "--runner", RUNNER, "--scenario", script,
                     "--factory", factory, "--image", image, success=False)
        self.assertEqual(existing.read_bytes(), b"keep")
        self.assertFalse((factory / "new.ppm").exists())

    def test_unicode_report_under_non_utf8_locale(self):
        self.project["name"] = "Русский циферблат"
        self.source.write_text(json.dumps(self.project), encoding="utf-8")
        environment = dict(os.environ, PYTHONIOENCODING="cp1252", PYTHONUTF8="0",
                           PYTHONCOERCECLOCALE="0", LC_ALL="C")
        result = self.cli("build", self.source, self.output, "--validator", VALIDATOR,
                          env=environment)
        self.assertEqual(json.loads(result.stdout)["name"], self.project["name"])

    def test_corrupt_package(self):
        self.compile()
        data = bytearray(self.output.read_bytes())
        data[-1] ^= 1
        self.output.write_bytes(data)
        result = self.cli("check", self.output, "--validator", VALIDATOR, success=False)
        self.assertIn("integrity_failed", result.stderr)

    def test_failed_build_preserves_output(self):
        self.compile()
        previous = self.output.read_bytes()
        self.project["components"][0]["permissions"] = ["unknown.permission"]
        self.compile(success=False)
        self.assertEqual(previous, self.output.read_bytes())

    def test_missing_resource_permission(self):
        self.project["components"][0]["ui"].append(
            {"kind": "image", "resource": 100, "w": 1, "h": 1})
        self.assertIn("permission_denied", self.compile(success=False).stderr)

    def test_missing_resource(self):
        self.project["components"][0]["permissions"].append("ui.resources")
        self.project["components"][0]["ui"].append(
            {"kind": "image", "resource": 100, "w": 1, "h": 1})
        self.assertIn("invalid_package", self.compile(success=False).stderr)

    def test_duplicate_component_ids(self):
        self.project["components"].append(dict(self.project["components"][0]))
        self.compile(success=False)

    def test_budget_rejected(self):
        self.project["components"][0]["budget"] = {"internal": 1, "external": 0, "instructions": 4096}
        self.assertIn("quota_exceeded", self.compile(success=False).stderr)

    def test_code_and_styles_not_silently_discarded(self):
        for field in ("logic", "javascript", "lua", "code", "script", "styles", "css"):
            with self.subTest(field=field):
                self.project[field] = "source"
                self.compile(success=False)
                del self.project[field]
                self.project["components"][0][field] = "source"
                self.compile(success=False)
                del self.project["components"][0][field]

    def test_source_not_overwritten(self):
        self.source.write_text(json.dumps(self.project))
        previous = self.source.read_bytes()
        self.cli("build", self.source, self.source, "--validator", VALIDATOR, success=False)
        self.assertEqual(previous, self.source.read_bytes())

    def assert_collision(self, tool, source, output, *args):
        before = {path: path.read_bytes() for path in self.root.iterdir() if path.is_file()}
        result = subprocess.run([sys.executable, ROOT / "tools" / tool, source, output, *args],
                                capture_output=True, cwd=self.root)
        self.assertEqual(before, {path: path.read_bytes() for path in self.root.iterdir()
                                  if path.is_file()})
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(b"output must not overwrite", result.stderr)

    def test_compiler_source_collision(self):
        self.source.write_text(json.dumps(self.project))
        self.assert_collision("compile_ignite.py", self.source, self.source)

    def test_compiler_hardlink_collision(self):
        self.source.write_text(json.dumps(self.project))
        self.output.hardlink_to(self.source)
        self.assert_collision("compile_ignite.py", self.source, self.output)
        self.cli("build", self.source, self.output, "--validator", VALIDATOR, success=False)
        self.assertTrue(self.output.samefile(self.source))

    def test_resource_and_preview_collisions(self):
        shutil.copytree(ROOT / "examples/icons", self.root, dirs_exist_ok=True)
        image = self.root / "main.png"
        self.assert_collision("compile_ignite.py", self.source, image)
        self.assert_collision("flim.py", image, self.output, "--preview", image)
        self.assert_collision("flim.py", image, self.output, "--preview", "missing/../main.png")

    def test_project_preview_rejected_before_writing(self):
        shutil.copytree(ROOT / "examples/icons", self.root, dirs_exist_ok=True)
        self.project = json.loads(self.source.read_text(encoding="utf-8"))
        self.compile()
        original = self.output.read_bytes()
        mask = self.root / "mask.png"
        original_mask = mask.read_bytes()
        other = self.root / "unrelated.png"
        other.write_bytes(b"keep")
        for value in ("mask.png", other.name, "", None):
            with self.subTest(value=value):
                self.project["resources"][0]["preview"] = value
                result = self.compile(success=False)
                self.assertIn("resources[].preview", result.stderr)
                self.assertEqual(mask.read_bytes(), original_mask)
                self.assertEqual(other.read_bytes(), b"keep")
                self.assertEqual(self.output.read_bytes(), original)
                with self.assertRaisesRegex(ValueError, r"resources\[\]\.preview"):
                    compile_project(self.project, self.root)

    def test_explicit_flim_preview(self):
        image = ROOT / "examples/icons/main.png"
        preview = self.root / "preview.png"
        subprocess.run([sys.executable, ROOT / "tools/flim.py", image, self.output,
                        "--preview", preview], cwd=self.root, capture_output=True, check=True)
        self.assertTrue(preview.read_bytes().startswith(b"\x89PNG\r\n\x1a\n"))

    def test_raw_builder_section_collision(self):
        section = self.root / "manifest.bin"
        section.write_bytes(b"{}")
        self.source.write_text(json.dumps([{"id": 1, "type": "manifest", "path": section.name}]))
        self.assert_collision("build_package.py", self.source, section)

    def test_lua_include_collision(self):
        include = self.root / "include.lua"
        include.write_text("local count = 1")
        (self.root / "main.lua").write_text("return {update=function() end}")
        self.project["components"][0].update(
            capabilities=65, budget={"internal": 49152, "external": 0, "instructions": 4096},
            logic={"language": "lua", "path": "main.lua", "includes": [include.name]})
        self.source.write_text(json.dumps(self.project))
        self.assert_collision("compile_ignite.py", self.source, include)

    def test_preview_and_output_collision(self):
        shutil.copytree(ROOT / "examples/icons", self.root, dirs_exist_ok=True)
        image = self.root / "main.png"
        output = self.root / "preview.png"
        result = subprocess.run([sys.executable, ROOT / "tools/flim.py", image, output,
                                 "--preview", output], cwd=self.root, capture_output=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(b"distinct files", result.stderr)
        self.assertFalse(output.exists())

    def test_missing_validator(self):
        self.source.write_text(json.dumps(self.project))
        self.cli("build", self.source, self.output, "--validator", self.root / "missing", success=False)
        self.assertFalse(self.output.exists())

    def test_component_manifest_service_envelope_and_local_declarations(self):
        (self.root / "main.lua").write_text("return {update=function() end}")
        (self.root / "service.lua").write_text("return {event=function() end}")
        self.project = {
            "id": "test.components", "name": "Components", "publisher": "tests", "version": 1,
            "components": [
                {"id": "main", "type": "app", "app_api": 1, "capabilities": 65,
                 "budget": {"internal": 49152, "external": 0, "instructions": 4096},
                 "permissions": ["ui.render"], "logic": {"language": "lua", "path": "main.lua"},
                 "ui": [{"kind": "rect", "w": 280, "h": 240}]},
                {"id": "worker", "type": "service", "capabilities": 64,
                 "budget": {"internal": 98304, "external": 1024, "instructions": 12000},
                 "permissions": ["storage.private", "app.background.execute"],
                 "logic": {"language": "lua", "path": "service.lua"}},
            ]}
        if WITHOUT_LUA:
            self.compile(success=False)
            return
        report = json.loads(self.compile().stdout)
        self.assertEqual(report["declared_budget"], {"internal_bytes": 98304, "external_bytes": 1024, "instructions": 12000})
        self.assertTrue(report["required_capabilities"] & 16384)
        # The service never declares ui.render; union grants must not become its local rights.
        self.assertNotIn("ui.render", self.project["components"][1]["permissions"])
        for root_field, value in (("budget", {}), ("permissions", []), ("capabilities", 1), ("logic", {}), ("app_api", 1)):
            self.project[root_field] = value
            self.compile(success=False)
            del self.project[root_field]
        service = self.project["components"][1]
        service["permissions"].append("ui.render")
        self.compile(success=False)
        service["permissions"].pop()
        service["permissions"].remove("app.background.execute")
        self.compile(success=False)
        service["permissions"].append("app.background.execute")
        service["logic"]["section"] = 20
        self.project["components"][0]["logic"]["section"] = 20
        self.compile(success=False)
        del self.project["components"][0]["logic"]["section"]
        del service["logic"]["section"]
        self.project["components"].append(dict(service, id="second"))
        self.compile(success=False)

    def test_all_factory_projects(self):
        for source in (ROOT / "system").glob("*.json"):
            with self.subTest(source=source.name):
                requires_lua = any("logic" in c for c in json.loads(source.read_text(encoding="utf-8"))["components"])
                if WITHOUT_LUA and requires_lua:
                    result = self.cli("build", source, self.output, "--validator", VALIDATOR, success=False)
                    self.assertIn("not_supported", result.stderr)
                else:
                    self.cli("build", source, self.output, "--validator", VALIDATOR)


if __name__ == "__main__":
    unittest.main()
