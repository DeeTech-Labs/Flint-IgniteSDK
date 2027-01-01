#!/usr/bin/env python3
"""Inspect the index of a package accepted by the native SDK validator."""

import argparse
import json
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


HEADER = struct.Struct("<8sHHIIIII32s")
ENTRY = struct.Struct("<IHHIIII")
LIMITS = ("package_bytes", "resource_bytes", "internal_bytes", "external_bytes", "instructions")


def nonnegative(value):
    number = int(value)
    if number < 0:
        raise argparse.ArgumentTypeError("expected a non-negative integer")
    return number


def add_arguments(parser):
    parser.add_argument("package", type=Path, help="path to the .ignit package")
    validator = Path(__file__).resolve().with_name("ignite-check.exe" if os.name == "nt" else "ignite-check")
    parser.add_argument("--validator", type=Path, default=validator,
                        help="path to ignite-check (default: next to the script)")
    parser.add_argument("--json", action="store_true", help="print a machine-readable report")
    for key in LIMITS:
        parser.add_argument("--max-" + key.replace("_", "-"), type=nonnegative,
                            help=f"maximum {key.replace('_', ' ')} (inclusive)")


def validate_snapshot(path, validator):
    from build_package import MAX_PACKAGE_BYTES

    # The validator and index reader must see the same bytes, even during a rebuild.
    with path.open("rb") as stream:
        data = stream.read(MAX_PACKAGE_BYTES + 1)
    if len(data) > MAX_PACKAGE_BYTES:
        raise ValueError("quota_exceeded: package exceeds 1 MiB")
    with tempfile.TemporaryDirectory(prefix="ignite-inspect-") as directory:
        snapshot = Path(directory) / "package.ignit"
        snapshot.write_bytes(data)
        result = subprocess.run([str(validator.resolve()), str(snapshot)], capture_output=True,
                                encoding="utf-8")
    if result.returncode:
        raise ValueError(result.stderr.strip() or f"native validator exited with {result.returncode}")
    report = json.loads(result.stdout)
    if not isinstance(report, dict) or report.get("runtime_compatible") is not True:
        raise ValueError("invalid native validator report")
    if not all(isinstance(report.get(key), expected) for key, expected in (
            ("id", str), ("name", str), ("publisher", str), ("version", int),
            ("required_capabilities", int), ("permissions", list), ("components", list),
            ("declared_budget", dict))):
        raise ValueError("invalid native validator report")
    if not all(type(report["declared_budget"].get(key)) is int for key in
               ("internal_bytes", "external_bytes", "instructions")):
        raise ValueError("invalid native validator report")
    return data, report


def inspect_package(args):
    from build_package import MAX_MANIFEST_BYTES, MAX_PACKAGE_BYTES, TYPES
    from compile_ignite import COMPONENTS

    section_names = {number: name for name, number in TYPES.items()}
    component_names = {number: name for name, number in COMPONENTS.items()}
    data, report = validate_snapshot(args.package, args.validator)
    _, version, header_bytes, revision, size, count, index_offset, _, _ = HEADER.unpack_from(data)
    if (size != len(data) or size != report["package_bytes"]
            or revision != report["contract_revision"]):
        raise ValueError("native validator report does not match the package")
    sections = []
    for index in range(count):
        ident, kind, _, offset, length, _, _ = ENTRY.unpack_from(data, index_offset + index * ENTRY.size)
        sections.append({"id": ident, "type": section_names[kind], "offset": offset, "bytes": length})
    totals = {}
    for section in sections:
        total = totals.setdefault(section["type"], {"count": 0, "bytes": 0})
        total["count"] += 1
        total["bytes"] += section["bytes"]
    index_bytes = ENTRY.size * count
    payload_bytes = sum(item["bytes"] for item in sections)
    manifest = next(item for item in sections if item["type"] == "manifest")
    report["manifest_format"] = data[manifest["offset"]:manifest["offset"] + 4].decode("ascii")
    report["package_version"] = version
    report["sections"] = sections
    report["section_totals"] = totals
    report["layout"] = {"header_bytes": header_bytes, "index_bytes": index_bytes,
                        "payload_bytes": payload_bytes,
                        "padding_bytes": size - header_bytes - index_bytes - payload_bytes}
    for component in report["components"]:
        component["type_name"] = component_names[component["type"]]
    values = {"package_bytes": size, "manifest_bytes": totals["manifest"]["bytes"],
              "resource_bytes": totals.get("resource", {}).get("bytes", 0),
              **report["declared_budget"]}
    limits = {"package_bytes": MAX_PACKAGE_BYTES, "manifest_bytes": MAX_MANIFEST_BYTES}
    for key in LIMITS:
        maximum = getattr(args, "max_" + key)
        if maximum is not None:
            limits[key] = min(maximum, limits.get(key, maximum))
    report["usage"] = {key: {"used": value, "limit": limits.get(key)}
                       for key, value in values.items()}
    report["exceeded"] = [key for key, limit in limits.items() if values[key] > limit]
    report["ok"] = not report["exceeded"]
    return report


def table(report):
    lines = [
        f"{report['id']} v{report['version']} | {report['name']} | {report['publisher']}",
        f"Package v{report['package_version']} | {report['manifest_format']} | contract 0x{report['contract_revision']:08x}"
        f" | capabilities 0x{report['required_capabilities']:x}",
        "Runtime compatible | device fit and publisher unverified",
        "",
        f"{'Metric':<20} {'Used':>12} {'Limit':>12}  Status",
    ]
    for name, metric in report["usage"].items():
        limit = metric["limit"]
        status = "-" if limit is None else "OK"
        if name in report["exceeded"]:
            status = "EXCEEDED"
        lines.append(f"{name:<20} {metric['used']:>12} {limit if limit is not None else '-':>12}  {status}")
    lines.extend(["", "Layout (bytes)  " + "  ".join(
        f"{key}={value}" for key, value in report["layout"].items()),
        f"{'Section ID':>10}  {'Type':<12} {'Offset':>10} {'Bytes':>10}"])
    for section in report["sections"]:
        lines.append(f"{section['id']:>10}  {section['type']:<12} {section['offset']:>10} {section['bytes']:>10}")
    lines.extend(["", f"{'Type':<12} {'Count':>10} {'Bytes':>10}"])
    for kind, total in report["section_totals"].items():
        lines.append(f"{kind:<12} {total['count']:>10} {total['bytes']:>10}")
    lines.extend(["", f"Components ({len(report['components'])})"])
    for component in report["components"]:
        lines.append(f"  {component['id']}  {component['type_name']}")
    lines.extend(["", f"Permissions ({len(report['permissions'])})"])
    for permission in report["permissions"]:
        scope = json.dumps(permission["scope"], ensure_ascii=False)
        lines.append(f"  {permission['id']}  {scope}")
    return "\n".join(lines)


def run(args):
    try:
        report = inspect_package(args)
        output = json.dumps(report, sort_keys=True, indent=2) if args.json else table(report)
    except (ImportError, SyntaxError, OSError, ValueError, KeyError, TypeError, struct.error, StopIteration) as error:
        if args.json:
            print(json.dumps({"ok": False, "error": str(error)}, sort_keys=True))
        else:
            print(f"Ignite inspect: {error}", file=sys.stderr)
        return 1
    print(output)
    return 0 if report["ok"] else 1


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    add_arguments(parser)
    return run(parser.parse_args(argv))


if __name__ == "__main__":
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8")
    sys.exit(main())
