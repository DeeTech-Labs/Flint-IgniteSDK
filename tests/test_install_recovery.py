"""Restart Core on the same store at every package publication boundary."""
import json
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


with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    source = ROOT / "examples/counter"
    project = json.loads((source / "project.json").read_text(encoding="utf-8"))
    project["version"] = 2
    candidate = root / "candidate.ignit"
    candidate.write_bytes(compile_project(project, source))
    original = EXAMPLES_DIR / "counter/sample.ignit"
    for operation, rename, step in product(("first", "update"), ("open", "reopen"), range(1, 5)):
        store = root / f"{operation}-{rename}-{step}"
        args = [sys.argv[1], store, FACTORY_DIR, original, candidate, operation, rename, str(step)]
        result = subprocess.run([*args, "interrupt"], timeout=10)
        if result.returncode != 42:
            raise RuntimeError(f"{store.name} did not reach the cutoff (exit {result.returncode})")
        # Inspect the unmodified store before Core can roll back or collect orphan objects.
        prior = original if operation == "update" else None
        check_reference(store / "example.counter.ref", candidate if step == 4 else prior)
        check_reference(store / "example.counter.ref.previous", prior if step >= 2 else None)
        staged = store / "incoming.part"
        if step < 3:
            if staged.read_bytes() != candidate.read_bytes():
                raise RuntimeError(f"Staging data changed after {store.name}")
        elif staged.exists() or not any(
            obj.read_bytes() == candidate.read_bytes() for obj in store.glob("*.ignit")
        ):
            raise RuntimeError(f"Candidate was not moved intact after {store.name}")
        subprocess.run([*args, "recover"], timeout=10, check=True)
