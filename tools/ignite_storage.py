"""Read-only logical byte accounting for two flat, offline SDK directories."""

import json
import os
import re
import stat
import subprocess
from collections import Counter
from contextlib import contextmanager
from pathlib import Path

from build_package import HEADER, MAX_PACKAGE_BYTES
from compile_ignite import identifier

OBJECT = re.compile(r"[0-9a-f]{64}\.ignit")
TRANSFER = {"incoming.part" + suffix for suffix in ("", ".meta", ".old", ".meta.old", ".tmp", ".meta.tmp")}
SYSTEM = {".owner", "settings.bin", "grants.bin", "epoch", "alarms.bin", "last-sync.bin"}
COLUMNS = ("factory", "active", "rollback", "shadowed", "priority_unknown",
           "private", "shared", "references")
OTHER = ("transfer", "system", "pending", "unknown")


class AccountingError(Exception):
    """Only fixed diagnostic codes may reach the report."""


def valid_id(value):
    try:
        identifier(value)
        return True
    except ValueError:
        return False


def pending(name):
    if re.fullmatch(r"[0-9a-f]{64}\.r\.tmp", name):
        return True
    for suffix in (".removing", ".ref.previous", ".ref.previous.tmp", ".ref.tmp"):
        if name.endswith(suffix):
            return valid_id(name[:-len(suffix)])
    if name.endswith(".tmp"):
        base = name[:-4]
        return (base in SYSTEM or
                (base.startswith("app-") and base.endswith(".kv") and valid_id(base[4:-3])) or
                (base.startswith("shared-") and base.endswith(".bin") and valid_id(base[7:-4])))
    return False


def linked(info):
    return stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT


def file_identity(info):
    # Windows CPython 3.12 can report creation time for stat().st_ctime_ns
    # and metadata change time for fstat(). Compare creation times across APIs.
    timestamp = info.st_ctime_ns
    if os.name == "nt":
        timestamp = getattr(info, "st_birthtime_ns", timestamp)
    return info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, timestamp, info.st_nlink


def fingerprint(info):
    # Within the same API, also detect metadata changes during a read or scan.
    return file_identity(info), info.st_ctime_ns


@contextmanager
def directory(path):
    # A component-by-component walk also rejects links in the supplied parent path.
    if ".." in path.parts:
        raise ValueError("parent_component")
    path = path.absolute()
    current = Path(path.anchor)
    fd = None
    try:
        if os.name != "nt":
            flags = os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW
            fd = os.open(current, flags)
        for part in path.parts[1:]:
            current /= part
            if fd is None:
                info = current.lstat()
                if linked(info) or not stat.S_ISDIR(info.st_mode):
                    raise ValueError("unsafe_directory")
            else:
                child = os.open(part, flags, dir_fd=fd)
                os.close(fd)
                fd = child
        yield path, fd
    finally:
        if fd is not None:
            os.close(fd)


def snapshot(path, fd):
    with os.scandir(fd if fd is not None else path) as entries:
        return {entry.name: os.stat(entry.name if fd is not None else path / entry.name,
                                    dir_fd=fd, follow_symlinks=False) for entry in entries}


def open_regular(path, fd, name):
    if fd is not None:
        return os.open(name, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK, dir_fd=fd)
    # Windows: open the reparse point itself so a replaced leaf cannot redirect reads.
    import ctypes
    import msvcrt
    from ctypes import wintypes

    create = ctypes.WinDLL("kernel32", use_last_error=True).CreateFileW
    create.argtypes = (wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID,
                       wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE)
    create.restype = wintypes.HANDLE
    generic_read, share_read, open_existing = 0x80000000, 1, 3
    open_reparse_point = 0x00200000
    handle = create(str(path / name), generic_read, share_read, None, open_existing,
                    open_reparse_point, None)
    if handle == wintypes.HANDLE(-1).value:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        return msvcrt.open_osfhandle(handle, os.O_RDONLY | os.O_BINARY)
    except OSError:
        ctypes.windll.kernel32.CloseHandle(wintypes.HANDLE(handle))
        raise


def read_file(path, fd, name, info, limit):
    if info.st_size > limit:
        raise AccountingError("oversized")
    handle = open_regular(path, fd, name)
    with os.fdopen(handle, "rb") as stream:
        opened = os.fstat(handle)
        if file_identity(opened) != file_identity(info):
            raise AccountingError("changed")
        data = stream.read(limit + 1)
        if len(data) != opened.st_size or fingerprint(os.fstat(handle)) != fingerprint(opened):
            raise AccountingError("changed")
        return data


def identity(validator, data):
    result = subprocess.run([validator, "--storage-identity"], input=data, capture_output=True,
                            timeout=10)
    if result.returncode:
        raise AccountingError("unverified_package")
    item = json.loads(result.stdout)
    if (not isinstance(item, dict) or not isinstance(item.get("id"), str)
            or not valid_id(item["id"]) or not isinstance(item.get("publisher"), str)
            or type(item.get("version")) is not int or len(data) < HEADER.size):
        raise AccountingError("invalid_reader")
    return item


class Inventory:
    def __init__(self, validator):
        self.validator = validator.absolute()
        self.rows = {}
        self.issues = Counter()
        self.roots = {}
        self.factory_ids = set()
        self.factory_incomplete = False
        self.directories = set()

    def scan(self, kind, path):
        totals = dict.fromkeys((*COLUMNS, *OTHER), 0)
        totals["total"] = 0
        self.roots[kind] = totals
        if kind == "factory":
            self.factory_incomplete = True
        try:
            with directory(path) as (root, fd):
                info = root.lstat() if fd is None else os.fstat(fd)
                key = info.st_dev, info.st_ino
                if key in self.directories:
                    self.issues["duplicate_root"] += 1
                    return
                self.directories.add(key)
                entries = snapshot(root, fd)
                files = {}
                for name, info in entries.items():
                    if linked(info) or not stat.S_ISREG(info.st_mode) or info.st_nlink != 1:
                        self.issues["unsafe_entry"] += 1
                    else:
                        files[name] = info
                self.account(kind, root, fd, files, totals, entries)
                after = snapshot(root, fd)
                if ({n: fingerprint(i) for n, i in entries.items()} !=
                        {n: fingerprint(i) for n, i in after.items()}):
                    self.issues["changed"] += 1
                if kind == "factory":
                    self.factory_incomplete = bool(self.issues)
        except (OSError, ValueError):
            self.issues["unreadable_root"] += 1

    def account(self, kind, root, fd, files, totals, entries):
        remaining = set(files)

        def charge(name, category, package=None):
            if name not in remaining:
                return
            remaining.remove(name)
            size = files[name].st_size
            totals[category] += size
            if package:
                row = self.rows.setdefault(package, dict.fromkeys(COLUMNS, 0))
                row[category] += size

        def read(name, limit):
            if name not in files:
                raise AccountingError("missing_file")
            return read_file(root, fd, name, files[name], limit)

        def package_info(name):
            data = read(name, MAX_PACKAGE_BYTES)
            item = identity(self.validator, data)
            if kind == "storage" and HEADER.unpack_from(data)[-1].hex() + ".ignit" != name:
                raise AccountingError("digest_mismatch")
            return item

        def reference(name, package):
            charge(name, "references", package)
            data = read(name, 70)
            if not data.isascii() or not OBJECT.fullmatch(data.decode()):
                raise AccountingError("invalid_reference")
            obj = data.decode()
            item = package_info(obj)
            if item["id"] != package:
                raise AccountingError("id_mismatch")
            return obj, item

        for name in sorted(files):
            try:
                if kind == "factory":
                    if name.endswith(".ignit"):
                        package = package_info(name)["id"]
                        if package in self.factory_ids:
                            self.issues["duplicate_factory_id"] += 1
                        self.factory_ids.add(package)
                        charge(name, "factory", package)
                    continue
                if name in TRANSFER:
                    charge(name, "transfer")
                elif name in SYSTEM:
                    charge(name, "system")
                elif name.endswith(".ref") and valid_id(name[:-4]):
                    package = name[:-4]
                    if package + ".removing" in entries:
                        raise AccountingError("conflicting_removal")
                    obj, active = reference(name, package)
                    # A partial factory scan proves matches, but cannot rule out other IDs.
                    priority = None
                    if package in self.factory_ids:
                        priority = "shadowed"
                    elif self.factory_incomplete:
                        priority = "priority_unknown"
                    charge(obj, priority or "active", package)
                    staged = obj[:-6] + ".r.tmp"
                    previous = staged if staged in entries else name + ".previous"
                    if previous in entries:
                        backup, prior = reference(previous, package)
                        if backup == obj:
                            continue
                        if prior["publisher"] != active["publisher"] or prior["version"] >= active["version"]:
                            raise AccountingError("invalid_rollback")
                        charge(backup, priority or "rollback", package)
                elif name.startswith("app-") and name.endswith(".kv") and valid_id(name[4:-3]):
                    charge(name, "private", name[4:-3])
                elif name.startswith("shared-") and name.endswith(".bin") and valid_id(name[7:-4]):
                    charge(name, "shared", name[7:-4])
            except (OSError, subprocess.SubprocessError):
                self.issues["read_failed"] += 1
            except AccountingError as error:
                self.issues[str(error)] += 1
            except ValueError:
                self.issues["invalid_reader"] += 1

        # Unselected objects, including unpublished updates, cannot establish an owner.
        for name in sorted(remaining):
            if kind == "storage" and pending(name):
                charge(name, "pending")
            else:
                charge(name, "unknown")
        totals["total"] = sum(totals.values())


def run(args):
    inventory = Inventory(args.validator)
    if args.factory:
        inventory.scan("factory", args.factory)
    if args.storage_root:
        inventory.scan("storage", args.storage_root)
    report = {"unit": "logical_bytes", "data_attribution": "filename_only",
              "complete": not inventory.issues,
              "roots": inventory.roots, "packages": inventory.rows, "issues": inventory.issues}
    if args.json:
        print(json.dumps(report, sort_keys=True, indent=2))
    else:
        print("Logical bytes by package ID (private and shared data attributed by filename)")
        width = max([12, *map(len, inventory.rows)])
        print("ID".ljust(width), *(key.rjust(10) for key in COLUMNS))
        for package, row in sorted(inventory.rows.items()):
            print(package.ljust(width), *(str(row[key]).rjust(max(10, len(key))) for key in COLUMNS))
        for kind, totals in inventory.roots.items():
            print(kind, *(f"{key}={totals.get(key, 0)}" for key in (*OTHER, "total")))
        if inventory.issues:
            print("Incomplete:", *(f"{k}={v}" for k, v in sorted(inventory.issues.items())))
    return int(bool(inventory.issues))
