"""Exercise offline accounting through the public CLI with real SDK packages."""

import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
CHECK = Path(sys.argv.pop(1)).resolve()
sys.path.insert(0, str(ROOT / "tools"))
from build_package import HEADER
from compile_ignite import compile_project
from ignite_storage import AccountingError, Inventory, directory, read_file, snapshot as scan_entries


class StorageTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="offline storage ")
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name).resolve()
        self.factory = self.root / "factory"
        self.store = self.root / "storage"
        self.factory.mkdir()
        self.store.mkdir()

    def package(self, version, publisher="demo", package="clock"):
        source = ROOT / "examples/counter/project.json"
        project = json.loads(source.read_text(encoding="utf-8"))
        project.update(id=package, version=version, publisher=publisher, name="Clock" + "!" * version)
        return compile_project(project, source.parent)

    def put(self, data):
        name = HEADER.unpack_from(data)[-1].hex() + ".ignit"
        (self.store / name).write_bytes(data)
        return name.encode()

    def invoke(self, *args, code=0):
        cmd = [sys.executable, "-B", ROOT / "tools/ignite.py", "storage", "--validator", CHECK]
        result = subprocess.run([*cmd, *args], cwd=self.root, capture_output=True, encoding="utf-8")
        self.assertEqual(result.returncode, code, result.stdout + result.stderr)
        self.assertNotIn("Traceback", result.stderr)
        return result.stdout

    def report(self, *args, code=0):
        text = self.invoke("--json", *args, code=code)
        self.assertNotIn("private-secret", text)
        report = json.loads(text)
        self.assertEqual(report["complete"], code == 0)
        for totals in report["roots"].values():
            self.assertEqual(totals["total"], sum(v for k, v in totals.items() if k != "total"))
        return report

    def test_windows_creation_and_change_times(self):
        # Windows CPython 3.12 exposes creation time as path ctime, while
        # fstat can expose ChangeTime. Both supply the same birthtime.
        data = b"\x00\r\n\x1a\xff"
        name = "binary.ignit"
        (self.factory / name).write_bytes(data)
        fields = dict(st_dev=5, st_ino=7, st_size=len(data), st_nlink=1,
                      st_mtime_ns=30, st_birthtime_ns=10)
        initial = SimpleNamespace(**fields, st_ctime_ns=10)
        opened = SimpleNamespace(**fields, st_ctime_ns=40)
        changed = SimpleNamespace(**fields, st_ctime_ns=41)
        with directory(self.factory) as (root, fd), patch("ignite_storage.os.name", "nt"):
            with patch("ignite_storage.os.fstat", side_effect=[opened, opened]):
                self.assertEqual(read_file(root, fd, name, initial, len(data)), data)
            with patch("ignite_storage.os.fstat", side_effect=[opened, changed]):
                with self.assertRaisesRegex(AccountingError, "changed"):
                    read_file(root, fd, name, initial, len(data))
            for key in ("st_dev", "st_ino", "st_size", "st_nlink", "st_mtime_ns", "st_birthtime_ns"):
                replaced = SimpleNamespace(**(fields | {key: 99}), st_ctime_ns=40)
                with self.subTest(key=key), patch("ignite_storage.os.fstat", return_value=replaced):
                    with self.assertRaisesRegex(AccountingError, "changed"):
                        read_file(root, fd, name, initial, len(data))

    def test_replaced_file_with_same_size_and_mtime(self):
        target = self.factory / "app.ignit"
        target.write_bytes(b"first")
        replacement = self.root / "replacement"
        replacement.write_bytes(b"other")
        with directory(self.factory) as (root, fd):
            initial = scan_entries(root, fd)[target.name]
            os.utime(replacement, ns=(initial.st_atime_ns, initial.st_mtime_ns))
            replacement.replace(target)
            with self.assertRaisesRegex(AccountingError, "changed"):
                read_file(root, fd, target.name, initial, 5)

    def test_factory_and_shadowed_user(self):
        data = self.package(1)
        (self.factory / "unrelated.ignit").write_bytes(data)
        (self.store / "clock.ref").write_bytes(self.put(data))
        self.assertEqual(self.report("--factory", self.factory)["packages"]["clock"]["factory"], len(data))
        both = self.report("--factory", self.factory, "--storage-root", self.store)
        row = both["packages"]["clock"]
        self.assertEqual((row["factory"], row["shadowed"], row["active"]), (len(data), len(data), 0))
        self.assertIn("clock", self.invoke("--factory", self.factory))
        (self.factory / "copy.ignit").write_bytes(data)
        self.assertIn("duplicate_factory_id", self.report("--factory", self.factory, code=1)["issues"])

    def test_factory_priority_requires_complete_scan(self):
        active, previous = self.package(2), self.package(1)
        (self.store / "clock.ref").write_bytes(self.put(active))
        (self.store / "clock.ref.previous").write_bytes(self.put(previous))
        args = ("--storage-root", self.store)
        for options in (args, (*args, "--factory", self.factory)):
            row = self.report(*options)["packages"]["clock"]
            self.assertEqual((row["active"], row["rollback"]), (len(active), len(previous)))

        known = self.package(1, package="known")
        (self.store / "known.ref").write_bytes(self.put(known))
        (self.factory / "known.ignit").write_bytes(known)
        (self.factory / "broken.ignit").write_bytes(b"broken")
        for path, issue in [(self.factory, "unverified_package"),
                            (self.root / "missing", "unreadable_root")]:
            with self.subTest(issue=issue):
                report = self.report(*args, "--factory", path, code=1)
                self.assertIn(issue, report["issues"])
                row = report["packages"]["clock"]
                self.assertEqual((row["active"], row["rollback"]), (0, 0))
                self.assertEqual(row["priority_unknown"], len(active) + len(previous))
                self.assertEqual(report["packages"]["known"]["shadowed"],
                                 len(known) if path == self.factory else 0)

    def test_factory_read_failure(self):
        obj = self.package(1)
        (self.store / "clock.ref").write_bytes(self.put(obj))
        (self.factory / "clock.ignit").write_bytes(obj)
        inventory = Inventory(CHECK)
        with patch("ignite_storage.open_regular", side_effect=PermissionError):
            inventory.scan("factory", self.factory)
        inventory.scan("storage", self.store)
        self.assertEqual(inventory.issues["read_failed"], 1)
        self.assertEqual(inventory.rows["clock"]["active"], 0)
        self.assertEqual(inventory.roots["storage"]["priority_unknown"], len(obj))

    def test_unreferenced_corruption_counts_as_unknown(self):
        data = b"broken"
        (self.store / ("0" * 64 + ".ignit")).write_bytes(data)
        for options in ((), ("--factory", self.factory)):
            report = self.report("--storage-root", self.store, *options)
            self.assertEqual(report["roots"]["storage"]["unknown"], len(data))
            self.assertEqual(report["packages"], {})
            self.assertEqual(report["issues"], {})

    def test_staged_rollback_and_read_only(self):
        current = self.package(3)
        previous = self.package(2)
        ref = self.put(current)
        (self.store / "clock.ref").write_bytes(ref)
        (self.store / "clock.ref.previous").write_bytes(self.put(self.package(1)))
        staged = self.store / (ref.decode()[:-6] + ".r.tmp")
        staged.write_bytes(self.put(previous))
        (self.store / "app-clock.kv").write_bytes(b"private-secret")
        (self.store / "shared-clock.bin").write_bytes(b"private-secret")
        (self.store / "settings.bin").write_bytes(b"settings")
        (self.store / "private-secret").write_bytes(b"xx")
        def snapshot():
            return {p.name: (p.read_bytes(), p.stat().st_mtime_ns) for p in self.store.iterdir()}

        before = snapshot()
        data = self.report("--storage-root", self.store)
        self.assertEqual(data, self.report("--storage-root", self.store))
        self.assertEqual(snapshot(), before)
        row = data["packages"]["clock"]
        self.assertEqual((row["active"], row["rollback"]), (len(current), len(previous)))
        self.assertEqual((row["private"], row["shared"]), (14, 14))
        totals = data["roots"]["storage"]
        self.assertEqual(totals["total"], sum(len(value[0]) for value in before.values()))
        self.assertEqual(totals["unknown"], len(self.package(1)) + 2)
        self.assertEqual(totals["pending"], 70)
        staged.write_bytes(ref)
        self.assertEqual(self.report("--storage-root", self.store)["packages"]["clock"]["rollback"], 0)
        staged.write_bytes(b"broken")
        self.assertIn("invalid_reference", self.report("--storage-root", self.store, code=1)["issues"])

    def test_unpublished_and_incoming(self):
        for name in ("incoming.part", "incoming.part.meta", "incoming.part.old",
                     "incoming.part.meta.old", "incoming.part.tmp", "incoming.part.meta.tmp",
                     "clock.removing", "clock.ref.tmp", "clock.ref.previous.tmp", "app-clock.kv.tmp"):
            (self.store / name).write_bytes(b"abc")
        data = self.report("--storage-root", self.store)
        self.assertEqual(data["packages"], {})
        totals = data["roots"]["storage"]
        self.assertEqual((totals["transfer"], totals["pending"]), (18, 12))

    def test_corrupt_or_mismatched_objects(self):
        ref = self.store / "clock.ref"
        for obj, issue in [(b"../private-secret", "invalid_reference"),
                           (b"0" * 64 + b".ignit", "missing_file"),
                           (self.put(self.package(2, package="other")), "id_mismatch")]:
            ref.write_bytes(obj)
            self.assertIn(issue, self.report("--storage-root", self.store, code=1)["issues"])
        name = self.put(self.package(2))
        ref.write_bytes(name)
        path = self.store / name.decode()
        path.write_bytes(self.package(3))
        self.assertIn("digest_mismatch", self.report("--storage-root", self.store, code=1)["issues"])
        path.write_bytes(b"broken")
        self.assertIn("unverified_package", self.report("--storage-root", self.store, code=1)["issues"])

    def test_unpublished_update_and_changed_snapshot(self):
        current = self.package(2)
        prospective = self.put(self.package(3))
        old = self.put(self.package(1))
        (self.store / "clock.ref").write_bytes(self.put(current))
        (self.store / "clock.ref.previous").write_bytes(old)
        (self.store / (prospective.decode()[:-6] + ".r.tmp")).write_bytes(self.put(current))
        data = self.report("--storage-root", self.store)
        totals = data["roots"]["storage"]
        self.assertEqual(totals["active"], len(current))
        self.assertEqual(totals["rollback"], len(self.package(1)))
        self.assertEqual(totals["unknown"], len(self.package(3)))
        self.assertEqual(totals["pending"], 70)
        self.assertEqual(totals["references"], 140)

        def change_after_scan(root, fd):
            entries = scan_entries(root, fd)
            (self.store / "late").touch()
            return entries

        inventory = Inventory(CHECK)
        with patch("ignite_storage.snapshot", side_effect=change_after_scan):
            inventory.scan("storage", self.store)
        self.assertEqual(inventory.issues["changed"], 1)

    def test_invalid_rollback(self):
        (self.store / "clock.ref").write_bytes(self.put(self.package(2)))
        for invalid in (self.package(3), self.package(1, publisher="other")):
            (self.store / "clock.ref.previous").write_bytes(self.put(invalid))
            data = self.report("--storage-root", self.store, code=1)
            self.assertIn("invalid_rollback", data["issues"])
            self.assertEqual(data["packages"]["clock"]["rollback"], 0)

    def test_unreadable_or_duplicate_root(self):
        self.invoke(code=2)
        self.report("--storage-root", self.root / "missing", code=1)
        self.report("--storage-root", self.store, "--factory", self.store, code=1)
        (self.store / "clock.ref").write_bytes(self.put(self.package(1)))
        inventory = Inventory(CHECK)
        with patch("ignite_storage.open_regular", side_effect=PermissionError):
            inventory.scan("storage", self.store)
        self.assertEqual(inventory.issues["read_failed"], 1)
        self.assertGreater(inventory.roots["storage"]["unknown"], 0)

    @unittest.skipIf(os.name == "nt", "POSIX links and FIFO")
    def test_no_links_or_special_files(self):
        outside = self.root / "private-secret"
        outside.write_bytes(self.package(1))
        (self.factory / "link.ignit").symlink_to(outside)
        os.link(outside, self.factory / "alias.ignit")
        os.mkfifo(self.factory / "pipe.ignit")
        data = self.report("--factory", self.factory, code=1)
        self.assertEqual(data["issues"]["unsafe_entry"], 3)
        self.assertEqual(data["roots"]["factory"]["total"], 0)
        alias = self.root / "alias"
        alias.symlink_to(self.root, target_is_directory=True)
        self.report("--factory", alias / "factory", code=1)

    def test_no_lua_execution(self):
        project = json.loads((ROOT / "examples/counter/project.json").read_text(encoding="utf-8"))
        (self.root / "main.lua").write_text('error("private-secret")', encoding="utf-8")
        project["components"][0]["logic"] = {"language": "lua", "path": "main.lua"}
        (self.factory / "app.ignit").write_bytes(compile_project(project, self.root))
        self.assertIn(project["id"], self.report("--factory", self.factory)["packages"])


if __name__ == "__main__":
    unittest.main()
