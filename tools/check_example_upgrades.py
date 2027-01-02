"""Check generated example upgrades using the Lua-enabled SDK validator."""
import argparse
import hashlib
from pathlib import Path

from ignite_inspect import validate_snapshot


def catalog(root, validator):
    packages = {}
    ids = {}
    for path in sorted(root.glob("*/sample.ignit")):
        try:
            data, info = validate_snapshot(path, validator)
        except (OSError, ValueError) as exc:
            raise ValueError(f"{path}: {exc}") from exc
        package = info["id"]
        if package in ids:
            raise ValueError(f"{path}: duplicate ID {package} from {ids[package]}")
        ids[package] = path
        key = package, info["publisher"]
        packages[key] = info["version"], hashlib.sha256(data).digest(), path
    if not packages:
        raise ValueError(f"{root}: no generated examples")
    return packages


def compare(base, current, validator):
    old, new = catalog(base, validator), catalog(current, validator)
    common = old.keys() & new.keys()
    for key in sorted(new.keys() - old.keys()):
        print("ADDED", *key)
    for key in sorted(old.keys() - new.keys()):
        print("REMOVED", *key)
    failures = 0
    for key in sorted(common):
        before, previous, _ = old[key]
        after, digest, path = new[key]
        if after < before or (after == before and digest != previous):
            print("ERROR", *key, f"v{before} -> v{after}: increase version in {path.parent.name}")
            failures += 1
    print(f"matched={len(common)} errors={failures}")
    return int(bool(failures))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path)
    parser.add_argument("current", type=Path)
    parser.add_argument("--validator", type=Path, required=True, help="path to ignite-check")
    args = parser.parse_args()
    try:
        raise SystemExit(compare(args.base, args.current, args.validator))
    except (OSError, ValueError) as error:
        parser.error(str(error))
