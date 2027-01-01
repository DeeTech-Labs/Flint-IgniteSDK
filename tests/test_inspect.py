"""Exercise the standalone report against the production validator and generated SDK samples."""

import hashlib
import json
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VALIDATOR = Path(sys.argv.pop(1)).resolve()
SAMPLES = Path(sys.argv.pop(1)).resolve()
WITHOUT_LUA = "--without-lua" in sys.argv
if WITHOUT_LUA:
    sys.argv.remove("--without-lua")
CLI = ROOT / "tools/ignite.py"
sys.path.insert(0, str(ROOT / "tools"))
from build_package import MAX_PACKAGE_BYTES, build


class InspectTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="ignite inspect ")
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.package = SAMPLES / "icons/sample.ignit"

    def invoke(self, *options, status=0, validator=VALIDATOR):
        result = subprocess.run([sys.executable, "-B", CLI, "inspect",
                                 self.package, "--validator", validator, *options],
                                capture_output=True, encoding="utf-8", cwd=self.root)
        self.assertEqual(result.returncode, status, result.stdout + result.stderr)
        return result

    def report(self, *options, status=0, validator=VALIDATOR):
        result = self.invoke("--json", *options, status=status, validator=validator)
        self.assertEqual(result.stderr, "")
        data = json.loads(result.stdout)
        self.assertEqual(data["ok"], status == 0)
        return data

    def test_help_and_standalone_equivalence(self):
        def invoke(*args):
            return subprocess.check_output([sys.executable, "-B", *args], cwd=self.root,
                                           encoding="utf-8")

        self.assertIn("inspect", invoke(CLI, "--help"))
        self.assertIn("--max-resource-bytes", invoke(CLI, "inspect", "--help"))
        standalone = invoke(ROOT / "tools/ignite_inspect.py", self.package,
                            "--validator", VALIDATOR, "--json")
        self.assertEqual(self.invoke("--json").stdout, standalone)

    def test_deterministic_report_and_layout(self):
        first = self.invoke("--json").stdout
        self.assertEqual(first, self.invoke("--json").stdout)
        data = json.loads(first)
        native = json.loads(subprocess.check_output([VALIDATOR, self.package]))
        for key in ("id", "publisher", "name", "version", "contract_revision", "declared_budget",
                    "required_capabilities", "permissions", "device_fit_verified", "publisher_verified"):
            self.assertEqual(data[key], native[key])
        self.assertEqual(data["package_version"], 1)
        self.assertEqual(data["manifest_format"], "FLM3")
        self.assertEqual(sum(data["layout"].values()), self.package.stat().st_size)
        self.assertEqual(data["layout"]["padding_bytes"], 0)
        self.assertEqual(data["section_totals"]["resource"]["count"], 4)
        self.assertEqual(data["usage"]["resource_bytes"]["used"],
                         sum(item["bytes"] for item in data["sections"] if item["type"] == "resource"))
        self.assertEqual(data["usage"]["package_bytes"]["limit"], MAX_PACKAGE_BYTES)
        self.assertEqual(data["usage"]["manifest_bytes"]["limit"], 4096)
        self.assertEqual([s["id"] for s in data["sections"]], [1, 2, 100, 101, 102, 103])
        text = self.invoke().stdout
        for value in ("Section ID", "Offset", "resource", "Components", "Permissions",
                      data["components"][0]["type_name"], data["id"]):
            self.assertIn(value, text)

    def test_components_and_scoped_permissions(self):
        self.package = SAMPLES / "thermometer-service/sample.ignit"
        if WITHOUT_LUA:
            self.assertIn("not_supported", self.report(status=1)["error"])
        else:
            data = self.report()
            self.assertEqual([c["type_name"] for c in data["components"]], ["app", "service"])
            self.assertEqual(data["section_totals"]["lua"]["count"], 2)
        self.package = SAMPLES / "pc-monitor/sample.ignit"
        self.assertIn("cpu,ram", self.invoke().stdout)
        self.assertEqual(self.report()["usage"]["resource_bytes"]["used"], 0)

    def test_limits_are_inclusive_and_fail_together(self):
        data = self.report()
        options = []
        for key in ("package_bytes", "resource_bytes", "internal_bytes", "external_bytes", "instructions"):
            options.extend(["--max-" + key.replace("_", "-"), str(data["usage"][key]["used"])])
        self.assertEqual(self.report(*options)["exceeded"], [])
        flags = ["--max-resource-bytes", "0", "--max-package-bytes", "1", "--max-instructions", "0"]
        failed = self.report(*flags, status=1)
        self.assertEqual(set(failed["exceeded"]), {"resource_bytes", "package_bytes", "instructions"})
        self.assertEqual(failed["sections"], data["sections"])
        self.assertIn("EXCEEDED", self.invoke(*flags, status=1).stdout)
        self.assertIn("non-negative", self.invoke("--max-instructions", "-1", status=2).stderr)

    def test_valid_padding_and_package_size_boundary(self):
        data = bytearray(self.package.read_bytes())
        count = struct.unpack_from("<I", data, 20)[0]
        padding = MAX_PACKAGE_BYTES - len(data)
        start = 64 + count * 24
        data[start:start] = bytes(padding)
        for index in range(count):
            pos = 64 + index * 24 + 8
            offset = struct.unpack_from("<I", data, pos)[0]
            struct.pack_into("<I", data, pos, offset + padding)
        struct.pack_into("<I", data, 16, len(data))
        data[32:64] = bytes(32)
        data[32:64] = hashlib.sha256(data).digest()
        self.package = self.root / "padded.ignit"
        self.package.write_bytes(data)
        self.assertEqual(self.report()["layout"]["padding_bytes"], padding)
        self.package.write_bytes(data + b"x")
        self.assertIn("quota_exceeded", self.report(status=1)["error"])

    def test_damaged_packages_and_native_errors(self):
        original = self.package.read_bytes()
        self.package = self.root / "bad.ignit"
        for data, error in ((b"", "invalid_package"), (original[:-1], "invalid_package"),
                            (original[:-1] + bytes([original[-1] ^ 1]), "integrity_failed"),
                            (original[:12] + bytes(4) + original[16:], "incompatible_contract"),
                            (build([(1, "manifest", b"FLM3")]), "invalid_package")):
            with self.subTest(error=error):
                self.package.write_bytes(data)
                report = self.report(status=1)
                self.assertIn(error, report["error"])
                self.assertNotIn("sections", report)
        self.assertEqual(self.invoke(status=1).stdout, "")
        self.assertIn("invalid_package", self.invoke(status=1).stderr)

    def test_missing_inputs_and_invalid_validator_response(self):
        self.assertIn("error", self.report(status=1, validator=self.root / "missing"))
        self.assertIn("error", self.report(status=1, validator=sys.executable))
        self.package = self.root / "missing.ignit"
        self.assertIn("error", self.report(status=1))


if __name__ == "__main__":
    unittest.main()
