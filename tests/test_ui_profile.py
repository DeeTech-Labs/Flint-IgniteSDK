"""Exercise the public profiler against compiled packages and the real Core simulator."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RUNNER = Path(sys.argv.pop(1)).resolve()
sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project

AREA = 280 * 240
STATIC = "return {update=function() end}"
MOVE = """
local x = 10
return {update=function(dt)
    if dt > 0 then x = x + 2 end
    ignite.set(2, 'x', x)
end}
"""


class ProfileTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="ui profile ")
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)

    def package(self, name, source=None):
        component = {
            "id": "main", "type": "app", "capabilities": 1, "permissions": ["ui.render"],
            "budget": {"internal": 49152, "external": 0, "instructions": 4096},
            "ui": [
                {"kind": "rect", "w": 280, "h": 240, "color": "#000000"},
                {"kind": "rect", "x": 10, "y": 20, "w": 8, "h": 5, "color": "#ffffff"},
                {"kind": "rect", "x": 50, "y": 50, "w": 8, "h": 5, "color": "#ffffff"},
            ],
        }
        if source is not None:
            component["capabilities"] |= 64
            component["permissions"].append("input.focused")
            component["logic"] = {"language": "lua", "path": "main.lua"}
            (self.root / "main.lua").write_text(source, encoding="utf-8")
        project = {"id": "demo.profile", "name": "Profile", "publisher": "demo",
                   "version": 1, "components": [component]}
        package = self.root / f"{name}.ignit"
        package.write_bytes(compile_project(project, self.root))
        return package

    def cli(self, *args, success=True):
        result = subprocess.run([sys.executable, ROOT / "tools/ignite.py", *args],
                                capture_output=True, text=True, encoding="utf-8", timeout=10)
        self.assertEqual(result.returncode == 0, success, result.stdout + result.stderr)
        if not success:
            self.assertEqual(result.stdout, "")
            self.assertNotIn("Traceback", result.stderr)
            return result.stderr
        return result.stdout

    def profile(self, package, *args, frames=5):
        output = self.cli("profile", package, "--runner", RUNNER, "--frames", str(frames), *args)
        package.with_suffix(".json").write_text(output, encoding="utf-8")
        return json.loads(output)

    def test_declarative_static_and_first_frame(self):
        package = self.package("plain")
        report = self.profile(package)
        self.assertFalse(report["scripted"])
        self.assertFalse(report["hardware_measured"])
        self.assertNotIn("host_timings", report)
        metrics = report["metrics"]
        self.assertEqual(metrics["scene_count"], 5)
        self.assertEqual(metrics["paint_count"], 1)
        self.assertEqual(metrics["unchanged_frames"], 4)
        self.assertEqual(metrics["full_frames"], 1)
        self.assertEqual(metrics["scene_ops"], 15)
        self.assertEqual(metrics["paint_ops"], 3)
        self.assertEqual(metrics["dirty_pixels"], AREA)
        self.assertEqual(metrics["max_update_pixels"], 0)
        self.assertEqual(metrics["logic_count"], 0)
        self.assertEqual(metrics["lua_peak_bytes"], 0)
        self.assertEqual(report["rates"]["dirty_percent"], 20)
        self.assertEqual(report["rates"]["update_dirty_percent"], 0)
        first = self.profile(package, frames=1)
        self.assertEqual(first["rates"]["dirty_percent"], 100)
        self.assertIsNone(first["rates"]["update_dirty_percent"])
        self.assertEqual(first["pixel_hash"], report["pixel_hash"])
        path = package.with_suffix(".json")
        delta = json.loads(self.cli("profile-diff", path, path))["delta"]
        self.assertIsNone(delta["update_dirty_percent"])
        self.cli("profile", package, "--runner", RUNNER, "--press-every", "1", success=False)

    def watchface(self):
        project = self.root / "face"
        self.cli("init", project, "--id", "demo.clock", "--publisher", "demo")
        manifest = json.loads((project / "project.json").read_text(encoding="utf-8"))
        manifest["components"].append({
            "id": "static", "type": "app", "capabilities": 1,
            "permissions": ["ui.render"],
            "budget": {"internal": 24576, "external": 0, "instructions": 4096},
            "ui": [{"kind": "rect", "w": 280, "h": 240, "color": "#ff0000"}],
        })
        package = self.root / "face.ignit"
        package.write_bytes(compile_project(manifest, project))
        return package

    def test_declarative_preview_time_locale_and_rollover(self):
        package = self.watchface()
        default = self.profile(package)
        self.assertEqual(default, self.profile(package, "--time", "10:09:00", "--locale", "en"))
        self.assertEqual(default["pixel_hash"], 2110121928)
        self.assertEqual(default["simulation"]["local_seconds"], 10 * 3600 + 9 * 60)
        self.assertEqual(default["simulation"]["locale"], "en")
        ru = self.profile(package, "--time", "12:34", "--locale", "ru")
        self.assertEqual(ru["pixel_hash"], 937573920)
        self.assertEqual(ru["metrics"]["paint_count"], 1)
        self.assertNotEqual(ru["pixel_hash"], self.profile(package, "--time", "12:34")["pixel_hash"])

        # The 31st 33 ms step crosses midnight. Both the date and minute must change.
        options = ("--component", "main", "--time", "23:59:59", "--locale", "ru")
        before = self.profile(package, *options, frames=30)
        after = self.profile(package, *options, frames=31)
        self.assertEqual(before["metrics"]["paint_count"], 1)
        self.assertEqual(after["metrics"]["paint_count"], 2)
        self.assertEqual(after["metrics"]["full_frames"], 1)
        self.assertEqual(after["metrics"]["unchanged_frames"], 29)
        self.assertTrue(0 < after["metrics"]["max_update_pixels"] < AREA)
        self.assertNotEqual(before["pixel_hash"], after["pixel_hash"])
        full = json.loads(self.cli("run", package, "--runner", RUNNER, *options,
                                   "--frames", "31", "--image", self.root / "clock.ppm"))
        self.assertEqual(after["pixel_hash"], full["pixel_hash"])
        self.assertEqual(after["simulation"]["local_seconds"], 86399)
        midnight = self.profile(package, "--time", "00:00")
        self.assertEqual(midnight["simulation"]["local_seconds"], 0)

    def test_declarative_clock_invalidation_without_visual_change(self):
        package = self.watchface()
        report = self.profile(package, "--component", "static", "--time", "23:59:59",
                              "--locale", "ru", frames=32)
        self.assertEqual(report["component"], "static")
        metrics = report["metrics"]
        self.assertGreaterEqual(metrics["invalidated_frames"], 2)
        self.assertEqual(metrics["paint_count"], 1)
        self.assertEqual(metrics["dirty_pixels"], AREA)
        self.assertEqual(metrics["paint_ops"], 1)
        self.assertEqual(report["rates"]["update_dirty_percent"], 0)

    def test_declarative_comparison_uses_effective_settings(self):
        package = self.watchface()
        a, b = self.root / "before.json", self.root / "after.json"
        base = ("profile", package, "--runner", RUNNER, "--frames", "2")
        self.assertEqual(self.cli(*base, "--output", a), "")
        b.write_text(self.cli(*base, "--locale", "en", "--time", "10:09"), encoding="utf-8")
        self.assertFalse(any(json.loads(self.cli("profile-diff", a, b))["delta"].values()))
        for args in [("--time", "10:09:01"), ("--locale", "ru")]:
            b.write_text(self.cli(*base, *args), encoding="utf-8")
            self.assertIn("settings differ", self.cli("profile-diff", a, b, success=False))
        bad = json.loads(a.read_text())
        for key, value in (("local_seconds", 86400), ("local_seconds", False), ("locale", "fr")):
            bad["simulation"][key] = value
            b.write_text(json.dumps(bad))
            self.assertIn("invalid profile", self.cli("profile-diff", a, b, success=False))
            bad = json.loads(a.read_text())

    def test_declarative_protects_inputs_and_rejects_invalid_options(self):
        package = self.watchface()
        source = self.root / "face/project.json"
        alias = self.root / "alias.json"
        alias.hardlink_to(package)
        report = self.root / "report.json"
        command = ("profile", package, "--runner", RUNNER, "--frames", "1")
        self.cli(*command, "--output", report)
        providers = self.root / "ignite-preview"
        shutil.copytree(RUNNER.parent / "ignite-preview", providers)
        runner = self.root / RUNNER.name
        shutil.copy2(RUNNER, runner)
        command = ("profile", package, "--runner", runner, "--frames", "1")
        protected = [package, alias, source, report, runner, *sorted(providers.glob("*.ignit"))]
        if os.name != "nt":
            link = self.root / "source-link"
            link.symlink_to(source)
            protected.append(link)
        snapshots = {path: path.read_bytes() for path in protected}
        for path in protected:
            self.cli(*command, "--output", path, success=False)
        self.cli("profile-diff", report, report, "--output", report, success=False)
        self.cli(*command, "--image", source, success=False)
        for path, original in snapshots.items():
            self.assertEqual(path.read_bytes(), original)
        new = self.root / "invalid.json"
        for args in [("--time", "24:00"), ("--time", "23:59:60"), ("--locale", "fr"),
                     ("--component", "absent"), ("--component", "../face")]:
            self.cli(*command, *args, "--output", new, success=False)
            self.assertFalse(new.exists())
        for options in [(source, "--profile"), ("-", "--profile", "--profile-timings"),
                        ("-", "--profile", "--scenario", self.root / "store", "")]:
            result = subprocess.run([RUNNER, package, "1", "0", *options],
                                    capture_output=True, timeout=10, cwd=self.root)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(result.stdout, b"")
        self.assertFalse((self.root / "store").exists())
        self.assertEqual(source.read_bytes(), snapshots[source])

    def test_lua_work_does_not_imply_repaint(self):
        package = self.package("still", STATIC)
        report = self.profile(package)
        metrics = report["metrics"]
        self.assertEqual(metrics["paint_count"], 1)
        self.assertEqual(metrics["logic_count"], 5)
        self.assertGreater(metrics["lua_used_bytes"], 0)
        self.assertTrue(metrics["lua_used_bytes"] <= metrics["lua_peak_bytes"] <= 32768)
        self.assertGreater(metrics["runtime_resident_bytes"], 0)
        self.assertGreater(metrics["runtime_native_heap_estimate"], 0)
        self.assertGreaterEqual(metrics["runtime_native_peak_estimate"],
                                metrics["runtime_native_heap_estimate"])

    def test_event_driven_lua_sleeps_between_presses(self):
        directory = ROOT / "examples/counter"
        project = json.loads((directory / "project.json").read_text(encoding="utf-8"))
        package = self.root / "counter.ignit"
        package.write_bytes(compile_project(project, directory))
        idle = self.profile(package)
        self.assertEqual(idle["metrics"]["paint_count"], 1)
        self.assertEqual(idle["metrics"]["logic_count"], 0)
        self.assertGreater(idle["metrics"]["lua_peak_bytes"], 0)
        active = self.profile(package, "--press-every", "2")
        self.assertEqual(active["metrics"]["paint_count"], 3)
        self.assertEqual(active["metrics"]["logic_count"], 3)
        self.assertNotEqual(idle["pixel_hash"], active["pixel_hash"])

    def test_incremental_matches_full_render(self):
        package = self.package("move", MOVE)
        report = self.profile(package)
        first = package.with_suffix(".json").read_bytes()
        self.profile(package)
        self.assertEqual(first, package.with_suffix(".json").read_bytes())
        metrics = report["metrics"]
        self.assertEqual(metrics["paint_count"], 5)
        self.assertEqual(metrics["full_frames"], 1)
        self.assertEqual(metrics["unchanged_frames"], 0)
        # Dirty covers both 8x5 positions, including the two columns to erase.
        self.assertEqual(metrics["max_update_pixels"], 50)
        self.assertEqual(metrics["dirty_pixels"], AREA + 4 * 50)
        self.assertEqual(report["rates"]["update_dirty_percent"], round(5000 / AREA, 6))
        self.assertEqual(metrics["paint_ops"], 3 + 4 * 2)
        final = json.loads(self.cli("run", package, "--runner", RUNNER, "--frames", "5",
                                    "--press-every", "0", "--image", self.root / "full.ppm"))
        self.assertEqual(final["pixel_hash"], report["pixel_hash"])
        self.assertEqual(final["lua_peak_bytes"], metrics["lua_peak_bytes"])

    def test_press_schedule_and_host_timings(self):
        package = self.package("input", """
local x = 10
return {update=function(dt, pressed)
    if pressed then x = x + 2 end
    ignite.set(2, 'x', x)
end}
""")
        report = self.profile(package, "--press-every", "2", "--host-timings")
        self.assertEqual(report["metrics"]["paint_count"], 3)
        self.assertEqual(report["metrics"]["dirty_pixels"], AREA + 2 * 50)
        for phase in ("scene", "paint", "logic"):
            times = report["host_timings"]
            self.assertGreaterEqual(times[phase + "_total_us"], times[phase + "_max_us"])
            self.assertGreaterEqual(times[phase + "_max_us"], 0)
        self.assertFalse(any(key.endswith("_us") for key in report["metrics"]))

    def test_signed_deltas_and_invalid_comparisons(self):
        still, move = self.package("still", STATIC), self.package("move", MOVE)
        self.profile(still, "--host-timings")
        self.profile(move)
        a, b = still.with_suffix(".json"), move.with_suffix(".json")
        diff = json.loads(self.cli("profile-diff", a, b))
        self.assertTrue(diff["pixel_hash_changed"])
        self.assertEqual(diff["delta"]["dirty_pixels"], 200)
        self.assertEqual(diff["delta"]["unchanged_frames"], -4)
        self.assertEqual(diff["delta"]["paint_ops"], 8)
        self.assertFalse(any(key.endswith("_us") for key in diff["delta"]))
        same = json.loads(self.cli("profile-diff", a, a))
        self.assertFalse(any(same["delta"].values()))
        self.profile(move, frames=4)
        self.cli("profile-diff", a, b, success=False)
        self.profile(move, "--press-every", "3")
        self.cli("profile-diff", a, b, success=False)
        bad = json.loads(a.read_text())
        bad["metrics"]["dirty_pixels"] = True
        for data in [json.dumps(bad), "{}", "{", " " * 16385]:
            b.write_text(data)
            self.cli("profile-diff", a, b, success=False)

    def test_failures_never_publish_a_partial_profile(self):
        package = self.package("fault", "return {update=function(dt) if dt > 0 then bad() end end}")
        self.assertIn("frame 0", self.cli("profile", package, "--runner", RUNNER, success=False))
        for option, value in [("--frames", "0"), ("--frames", "3601"), ("--press-every", "-1")]:
            self.cli("profile", package, "--runner", RUNNER, option, value, success=False)
        package.write_bytes(b"broken")
        self.cli("profile", package, "--runner", RUNNER, success=False)


if __name__ == "__main__":
    unittest.main()
