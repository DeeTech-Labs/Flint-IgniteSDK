#!/usr/bin/env python3
"""Compare the generated factory directories of independent OS and Flare builds."""

import argparse
import hashlib
import sys
from pathlib import Path

sys.dont_write_bytecode = True
from build_package import MAX_PACKAGE_BYTES, REVISION, check_integrity

SYSTEM = Path(__file__).resolve().parents[1] / "system"


def read_package(path):
    if path.is_symlink() or not path.is_file():
        raise ValueError("expected a regular file, not a directory or link")
    with path.open("rb") as stream:
        data = stream.read(MAX_PACKAGE_BYTES + 1)
    check_integrity(data)
    return data


def compare(os_dir, flare_dir):
    if os_dir.samefile(flare_dir):
        raise ValueError("OS and Flare must be independent directories")
    expected = {source.stem + ".ignit" for source in SYSTEM.glob("*.json")}
    if not expected:
        raise ValueError("no system projects found in SDK")
    catalogs = {
        "OS": {path.name: path for path in os_dir.iterdir()},
        "Flare": {path.name: path for path in flare_dir.iterdir()},
    }
    matched = 0
    errors = 0
    print(f"factory contract=0x{REVISION:08x} expected={len(expected)}")
    for name in sorted(expected.union(*catalogs.values())):
        packages = {}
        for side, files in catalogs.items():
            if name not in files:
                if name in expected:
                    print(f"ERROR {side} missing {name}")
                    errors += 1
                continue
            if name not in expected:
                print(f"ERROR {side} unexpected {name}")
                errors += 1
                continue
            try:
                packages[side] = read_package(files[name])
            except (OSError, ValueError) as error:
                print(f"ERROR {side} {name}: {error}")
                errors += 1
        if len(packages) != 2:
            continue
        if catalogs["OS"][name].samefile(catalogs["Flare"][name]):
            print(f"ERROR {name}: OS and Flare share the same file")
            errors += 1
        elif packages["OS"] != packages["Flare"]:
            print(f"ERROR {name}: different bytes")
            for side, data in packages.items():
                print(f"  {side} bytes={len(data)} sha256={hashlib.sha256(data).hexdigest()}")
            errors += 1
        else:
            data = packages["OS"]
            print(f"OK {name} bytes={len(data)} sha256={hashlib.sha256(data).hexdigest()}")
            matched += 1
    print(f"matched={matched} errors={errors}")
    return 1 if errors else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("os_factory", type=Path, help="OS generated/sdk/factory")
    parser.add_argument("flare_factory", type=Path, help="Flare platform/generated/factory")
    args = parser.parse_args()
    try:
        return compare(args.os_factory, args.flare_factory)
    except (OSError, ValueError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    sys.exit(main())
