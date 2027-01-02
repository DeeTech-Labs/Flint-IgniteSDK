"""Restart Core on the same store at every package publication boundary."""
import json
import shutil
import subprocess
import sys
import tempfile
from itertools import product
from pathlib import Path

from generated_paths import EXAMPLES_DIR, FACTORY_DIR, ROOT

sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project


def check_reference(path, expected):
    if expected is None:
        if path.exists():
            raise RuntimeError(f"Premature reference: {path}")
    elif (path.parent / path.read_text(encoding="ascii")).read_bytes() != expected.read_bytes():
        raise RuntimeError(f"Reference points to the wrong object: {path}")


def interrupt(args, mode):
    result = subprocess.run([*args, mode], timeout=10)
    if result.returncode != 42:
        raise RuntimeError(f"{args[1].name} did not reach the cutoff (exit {result.returncode})")


with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    source = ROOT / "examples/counter"
    project = json.loads((source / "project.json").read_text(encoding="utf-8"))
    original = EXAMPLES_DIR / "counter/sample.ignit"
    second, third = root / "v2.ignit", root / "v3.ignit"
    for version, output in ((2, second), (3, third)):
        project["version"] = version
        output.write_bytes(compile_project(project, source))

    renames = ("open", "reopen")
    faults = ("fail", "fail-restart", "retry", "defer", "defer-now", "defer-restart")
    for rename, mode in product(renames, faults):
        store = root / f"{mode}-{rename}"
        args = [sys.argv[1], store, FACTORY_DIR, original, second, third, "chain", rename]
        if mode.endswith("-restart"):
            interrupt([*args, "3"], mode)
            committed = mode == "defer-restart"
            check_reference(store / "example.counter.ref", third if committed else second)
            check_reference(store / "example.counter.ref.previous", original)
            recovery = ("4", "recover") if committed else ("3", "rollback")
            subprocess.run([*args, *recovery], timeout=10, check=True)
        else:
            subprocess.run([*args, "3", mode], timeout=10, check=True)
        if list(store.glob("*.tmp")):
            raise RuntimeError(f"Unexpected pending writes after {store.name}")

    for operation, rename, step in product(("first", "update", "chain"), renames, range(5)):
        store = root / f"{operation}-{rename}-{step}"
        chain = operation == "chain"
        candidate = third if chain else second
        args = [
            sys.argv[1], store, FACTORY_DIR, original, second, candidate, operation, rename, str(step)
        ]
        interrupt(args, "interrupt")
        # Inspect the unmodified store before Core can roll back or collect orphan objects.
        prior = second if chain else original if operation == "update" else None
        backup = original if chain else None
        check_reference(store / "example.counter.ref", candidate if step == 4 else prior)
        check_reference(store / "example.counter.ref.previous", prior if step == 4 else backup)
        staged = store / "incoming.part"
        if step < 3:
            if staged.read_bytes() != candidate.read_bytes():
                raise RuntimeError(f"Staging data changed after {store.name}")
        elif staged.exists() or not any(
            obj.read_bytes() == candidate.read_bytes() for obj in store.glob("*.ignit")
        ):
            raise RuntimeError(f"Candidate was not moved intact after {store.name}")
        if chain and step < 4:
            # Exercise rollback before any retry and retry on a copy of the same interrupted store.
            copy = shutil.copytree(store, root / f"rollback-{rename}-{step}")
            subprocess.run([args[0], copy, *args[2:], "rollback"], timeout=10, check=True)
        subprocess.run([*args, "recover"], timeout=10, check=True)
        if list(store.glob("*.tmp")):
            raise RuntimeError(f"Unexpected pending writes after {store.name}")
