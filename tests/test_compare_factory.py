"""Compare real CMake and firmware-style outputs, then exercise damaged copies."""

import hashlib
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from generated_paths import FACTORY_DIR, ROOT

TOOL = ROOT / "tools/compare_factory.py"


class FactoryComparisonTests(unittest.TestCase):
    def setUp(self):
        (ROOT / "temp").mkdir(exist_ok=True)
        work = tempfile.TemporaryDirectory(prefix="factory comparison ", dir=ROOT / "temp")
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)
        self.os_dir = self.root / "os"
        self.flare_dir = self.root / "flare"
        shutil.copytree(FACTORY_DIR, self.flare_dir)

    def compare(self, status, *directories):
        paths = directories or (self.os_dir, self.flare_dir)
        result = subprocess.run([sys.executable, "-B", TOOL, *paths],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, status, result.stdout + result.stderr)
        self.assertNotIn("Traceback", result.stderr)
        return result.stdout + result.stderr

    def test_independent_outputs_and_stable_report(self):
        self.assertFalse(list((ROOT / "factory").glob("*.ignit")))
        subprocess.run([sys.executable, "-B", ROOT / "tools/build_system.py",
                        "--output", self.os_dir, "--skip-examples"], check=True)
        report = self.compare(0, self.os_dir, FACTORY_DIR)
        self.assertEqual(report, self.compare(0))
        names = sorted(path.stem + ".ignit" for path in (ROOT / "system").glob("*.json"))
        self.assertEqual([line.split()[1] for line in report.splitlines() if line.startswith("OK ")],
                         names)
        self.assertIn(f"matched={len(names)} errors=0", report)
        self.assertIn(hashlib.sha256((FACTORY_DIR / "boot.ignit").read_bytes()).hexdigest(), report)

    def test_catalog_errors_on_both_sides(self):
        shutil.copytree(FACTORY_DIR, self.os_dir)
        for directory in (self.os_dir, self.flare_dir):
            (directory / "boot.ignit").unlink()
            (directory / "extra.ignit").write_bytes(b"extra")
        (self.flare_dir / "notes.txt").touch()
        (self.os_dir / "clock.ignit").unlink()
        (self.os_dir / "clock.ignit").mkdir()
        report = self.compare(1)
        for side in ("OS", "Flare"):
            self.assertIn(f"{side} missing boot.ignit", report)
            self.assertIn(f"{side} unexpected extra.ignit", report)
        self.assertIn("Flare unexpected notes.txt", report)
        self.assertIn("OS clock.ignit: expected a regular file", report)

    def test_identical_corruption_and_different_valid_containers(self):
        shutil.copytree(FACTORY_DIR, self.os_dir)
        for directory in (self.os_dir, self.flare_dir):
            package = directory / "boot.ignit"
            data = bytearray(package.read_bytes())
            data[-1] ^= 1
            package.write_bytes(data)
        (self.os_dir / "theme.ignit").write_bytes(b"")
        shutil.copyfile(self.os_dir / "clock.ignit", self.os_dir / "settings.ignit")
        report = self.compare(1)
        self.assertEqual(report.count("boot.ignit: corrupt package (SHA-256 mismatch)"), 2)
        self.assertIn("OS theme.ignit: corrupt package length", report)
        self.assertIn("settings.ignit: different bytes", report)
        self.assertEqual(report, self.compare(1))

    def test_contract_and_size(self):
        shutil.copytree(FACTORY_DIR, self.os_dir)
        package = self.flare_dir / "boot.ignit"
        data = bytearray(package.read_bytes())
        struct.pack_into("<I", data, 12, 0)
        data[32:64] = hashlib.sha256(data[:32] + bytes(32) + data[64:]).digest()
        package.write_bytes(data)
        (self.os_dir / "theme.ignit").write_bytes(bytes(1024 * 1024 + 1))
        report = self.compare(1)
        self.assertIn("Flare boot.ignit: contract 0x00000000 differs", report)
        self.assertIn("OS theme.ignit: corrupt package length", report)

    def test_same_invalid_header_with_consistent_digest(self):
        shutil.copytree(FACTORY_DIR, self.os_dir)
        # The two generators could agree on a malformed container. Match the
        # envelope checks in PackageValidation::begin before comparing bytes.
        oversized_index = (FACTORY_DIR / "theme.ignit").stat().st_size // 24 + 1
        for name, offset, value in (("boot", 20, 0), ("clock", 20, 1025),
                                    ("theme", 20, oversized_index), ("settings", 24, 65),
                                    ("status", 28, 1)):
            data = bytearray((FACTORY_DIR / f"{name}.ignit").read_bytes())
            struct.pack_into("<I", data, offset, value)
            data[32:64] = hashlib.sha256(data[:32] + bytes(32) + data[64:]).digest()
            for directory in (self.os_dir, self.flare_dir):
                (directory / f"{name}.ignit").write_bytes(data)
        report = self.compare(1)
        self.assertEqual(report.count("corrupt or unsupported package header"), 10)

    def test_missing_empty_and_same_directories(self):
        self.compare(2)
        self.os_dir.mkdir()
        self.assertIn("OS missing boot.ignit", self.compare(1))
        self.assertIn("independent directories", self.compare(2, self.flare_dir, self.flare_dir))

    def test_shared_package(self):
        self.os_dir.mkdir()
        try:
            os.link(self.flare_dir / "boot.ignit", self.os_dir / "boot.ignit")
        except OSError as error:
            self.skipTest(str(error))
        report = self.compare(1)
        self.assertIn("share the same file", report)

    def test_symlinked_package(self):
        self.os_dir.mkdir()
        try:
            (self.os_dir / "theme.ignit").symlink_to(self.flare_dir / "theme.ignit")
        except OSError as error:
            self.skipTest(str(error))
        self.assertIn("theme.ignit: expected a regular file", self.compare(1))


if __name__ == "__main__":
    unittest.main()
