"""Exercise the public CLI against the built host tools and a relocated SDK."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / "tools"
BIN = Path(sys.argv.pop(1)).resolve()
SUFFIX = ".exe" if os.name == "nt" else ""


class DoctorTests(unittest.TestCase):
    def invoke(self, *options, cli=TOOLS / "ignite.py", status=0, no_site=False):
        command = [sys.executable, "-B"]
        if no_site:
            command.append("-S")
        result = subprocess.run([*command, cli, "doctor", *options], capture_output=True,
                                encoding="utf-8", cwd=ROOT)
        self.assertEqual(result.returncode, status, result.stdout + result.stderr)
        self.assertEqual(result.stderr, "")
        return result.stdout

    def report(self, *options, status=0, **kwargs):
        data = json.loads(self.invoke("--json", *options, status=status, **kwargs))
        self.assertEqual(data["ok"], status == 0)
        return data

    def test_checkout(self):
        data = self.report("--build-dir", BIN)
        self.assertEqual(data["mode"], "checkout")
        self.assertTrue(data["simulator"]["scenarios"])
        self.assertTrue(data["checks"]["preview"]["ok"])
        self.assertIsInstance(data["simulator"]["lua"], bool)
        self.assertGreater(data["registry"]["services"], 0)
        self.assertGreater(data["registry"]["permissions"], 0)
        self.assertGreater(int(data["revision"], 16), 0)
        self.assertIn("OK compiler", self.invoke("--build-dir", BIN))

    def test_changed_registry(self):
        with tempfile.TemporaryDirectory(prefix="ignite registry ") as tmp:
            root = Path(tmp)
            tools = root / "tools"
            tools.mkdir()
            for name in ("ignite.py", "ignite_doctor.py", "ignite_inspect.py", "compile_ignite.py", "build_package.py"):
                shutil.copyfile(TOOLS / name, tools / name)
            shutil.copytree(ROOT / "spec", root / "spec")
            spec = root / "spec/sensors.json"
            spec.write_bytes(spec.read_bytes() + b"\n")
            data = self.report("--build-dir", BIN, cli=tools / "ignite.py", status=1)
            self.assertFalse(data["checks"]["registry"]["ok"])
            self.assertTrue(data["checks"]["revision"]["ok"])

    def test_invalid_paths(self):
        missing = BIN / "absent"
        data = self.report("--build-dir", BIN, "--validator", missing, "--runner",
                           BIN / ("ignite-check" + SUFFIX), status=1)
        self.assertIn(str(missing), data["checks"]["validator"]["detail"])
        self.assertFalse(data["checks"]["simulator"]["ok"])
        self.assertIn("FAIL validator", self.invoke("--validator", BIN, "--build-dir", BIN, status=1))

    def test_missing_pillow(self):
        data = self.report("--build-dir", BIN, no_site=True, status=1)
        self.assertFalse(data["checks"]["pillow"]["ok"])
        self.assertTrue(data["checks"]["compiler"]["ok"])

    def test_relocated_and_damaged_installation(self):
        with tempfile.TemporaryDirectory(prefix="ignite doctor ") as tmp:
            directory = Path(tmp)
            cli = directory / "ignite"
            shutil.copyfile(TOOLS / "ignite.py", cli)
            for name in ("ignite_doctor.py", "ignite_inspect.py", "compile_ignite.py", "build_package.py"):
                shutil.copyfile(TOOLS / name, directory / name)
            for name in ("ignite-check", "ignite-run"):
                shutil.copy2(BIN / (name + SUFFIX), directory)
            self.assertFalse(self.report(cli=cli, status=1)["checks"]["preview"]["ok"])
            providers = directory / "ignite-preview"
            shutil.copytree(BIN / "ignite-preview", providers)
            self.assertEqual(self.report(cli=cli)["mode"], "installed")
            theme = providers / "theme.ignit"
            original = theme.read_bytes()
            theme.write_bytes(original + b"changed")
            self.assertFalse(self.report(cli=cli, status=1)["checks"]["preview"]["ok"])
            theme.write_bytes(original)
            self.assertTrue(self.report(cli=cli)["checks"]["preview"]["ok"])
            builder = directory / "build_package.py"
            source = builder.read_text(encoding="utf-8")
            builder.write_text(source + "\nREVISION += 1\n", encoding="utf-8")
            self.assertFalse(self.report(cli=cli, status=1)["checks"]["revision"]["ok"])
            builder.write_text(source, encoding="utf-8")
            compiler = directory / "compile_ignite.py"
            compiler.unlink()
            self.assertFalse(self.report(cli=cli, status=1)["checks"]["compiler"]["ok"])
            compiler.write_text("invalid syntax !", encoding="utf-8")
            self.assertFalse(self.report(cli=cli, status=1)["checks"]["compiler"]["ok"])


if __name__ == "__main__":
    unittest.main()
