"""Exercise the PR check with real FLM3 packages, independent of source locations."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from generated_paths import ROOT

VALIDATOR = Path(sys.argv.pop(1)).resolve()

sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project


class ExampleUpgradeTests(unittest.TestCase):
    def setUp(self):
        (ROOT / "temp").mkdir(exist_ok=True)
        work = tempfile.TemporaryDirectory(dir=ROOT / "temp")
        self.addCleanup(work.cleanup)
        self.base = Path(work.name) / "base"
        self.current = Path(work.name) / "current"
        self.package(self.base)

    def package(self, root, directory="counter", version=2, changed=False, **fields):
        source = ROOT / "examples/counter"
        project = json.loads((source / "project.json").read_text(encoding="utf-8"))
        project.update(version=version, **fields)
        if changed:
            project["components"][0]["ui"][0]["color"] = "#503020"
        path = root / directory / "sample.ignit"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(compile_project(project, source))
        return path

    def compare(self, expected):
        result = subprocess.run([sys.executable, "-B", ROOT / "tools/check_example_upgrades.py",
                                 self.base, self.current, "--validator", VALIDATOR],
                                text=True, capture_output=True)
        report = result.stdout + result.stderr
        self.assertEqual(result.returncode, expected, report)
        self.assertNotIn("Traceback", report)
        return report

    def test_identical(self):
        self.package(self.current)
        self.assertIn("matched=1 errors=0", self.compare(0))

    def test_same_version_changed_payload(self):
        self.package(self.current, changed=True)
        self.assertIn("example.counter deetech v2 -> v2", self.compare(1))

    def test_upgrade_and_downgrade(self):
        self.package(self.current, changed=True, version=3)
        self.assertIn("matched=1 errors=0", self.compare(0))
        self.package(self.current, version=1)
        self.assertIn("v2 -> v1", self.compare(1))

    def test_rename_does_not_bypass_check(self):
        self.package(self.current, "renamed")
        self.assertIn("matched=1 errors=0", self.compare(0))
        self.package(self.current, "renamed", changed=True)
        self.assertIn("v2 -> v2", self.compare(1))

    def test_added_removed_and_different_publisher(self):
        self.package(self.base, "old", id="example.old")
        self.package(self.current, "new", id="example.new")
        self.package(self.current, version=1, publisher="other")
        report = self.compare(0)
        self.assertIn("ADDED example.new", report)
        self.assertIn("REMOVED example.old", report)
        self.assertIn("matched=0", report)

    def test_duplicate_and_damaged_package(self):
        self.package(self.current)
        duplicate = self.package(self.current, "duplicate")
        self.assertIn("duplicate ID", self.compare(2))
        self.package(self.current, "duplicate", publisher="other")
        self.assertIn("duplicate ID", self.compare(2))
        duplicate.write_bytes(b"damaged")
        self.assertIn("invalid_package", self.compare(2))


if __name__ == "__main__":
    unittest.main()
