import binascii
import copy
import hashlib
import json
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project
from ignite import scenario_script
RUN, CHECK = sys.argv[1:]
(ROOT / "temp").mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=ROOT / "temp") as directory:
    root = Path(directory)
    project_path = ROOT / "examples/counter/project.json"
    project = json.loads(project_path.read_text())
    package = root / "counter.ignit"
    data = compile_project(project, project_path.parent)
    assert data == compile_project(project, project_path.parent)
    package.write_bytes(data)
    subprocess.run([CHECK, str(package)], check=True, capture_output=True, timeout=5)
    def run(scenario, storage=None, success=True, env=None, clock=None):
        script = root / "scenario.json"
        script.write_text(json.dumps(scenario))
        args = [sys.executable, str(ROOT / "tools/ignite.py"), "run", str(package),
            "--scenario", str(script), "--runner", RUN, "--image", str(root / "counter.ppm")]
        if storage: args += ["--storage", str(storage)]
        if clock: args += ["--time", clock]
        result = subprocess.run(args, capture_output=True, text=True, timeout=10, env=env)
        assert (result.returncode == 0) == success, result.stdout + result.stderr
        return result
    scenario = json.loads((ROOT / "examples/counter/scenario.json").read_text())
    reports = [json.loads(run(scenario).stdout) for _ in range(2)]
    assert reports[0] == reports[1]
    if sys.platform != "win32":
        system_temp = root / "system-temp"
        system_temp.mkdir()
        alias = root / "temp-alias"
        alias.symlink_to(system_temp, target_is_directory=True)
        env = dict(os.environ, TMPDIR=str(alias))
        assert json.loads(run(scenario, env=env).stdout) == reports[0]
        assert not list(system_temp.iterdir())
        run(scenario, alias / "explicit", success=False, env=env)
        assert not list(system_temp.iterdir())
    store = root / "store"
    store.mkdir()
    foreign = store / "notes.tmp"
    foreign.write_bytes(b"keep")
    state = store / ".ignite-simulator"
    run(scenario, store)
    restored = {"steps": [{"op": "expect_text", "text": "Count: 2"}]}
    run(restored, store)
    assert foreign.read_bytes() == b"keep"
    assert set(store.iterdir()) == {foreign, state}

    # A Companion history record can coexist with a simulated RTC. It must
    # survive reopening the store, even with an interrupted atomic replacement.
    history = state / "last-sync.bin"
    body = struct.pack("<4sQ", b"FTS1", 1793592000)
    record = body + struct.pack("<I", binascii.crc32(body))
    history.write_bytes(record)
    incomplete = state / "last-sync.bin.tmp"
    incomplete.write_bytes(record[:6])
    run(restored, store, clock="12:34")
    assert history.read_bytes() == record and not incomplete.exists()

    # Restart at the .ref switch, before the staged predecessor has been renamed.
    replay = root / "interrupted-update"
    run(scenario, replay)
    replay_state = replay / state.name
    current = replay_state / "example.counter.ref"
    previous = replay_state / "example.counter.ref.previous"
    original = current.read_bytes()
    package.write_bytes(compile_project(dict(project, version=2), project_path.parent))
    run(restored, replay)
    assert current.read_bytes() != original and previous.read_bytes() == original
    pending = replay_state / (Path(current.read_text()).stem + ".r.tmp")
    previous.rename(pending)
    run(restored, replay)
    assert not pending.exists() and previous.read_bytes() == original
    assert (replay_state / original.decode("ascii")).read_bytes() == data
    # Uncommitted writes must also be admitted and discarded on startup.
    partial = [replay_state / name for name in (
        "example.counter.ref.previous.tmp", "example.counter.ref.tmp", "a" * 64 + ".r.tmp")]
    for path in partial:
        path.write_bytes(original)
    run(restored, replay)
    assert not any(path.exists() for path in partial)
    assert previous.read_bytes() == original
    package.write_bytes(data)

    def direct(storage, success):
        command = [RUN, str(package), "1", "0", str(root / "direct.ppm"),
            "--scenario", str(storage), str(root / "factory")]
        result = subprocess.run(command, input=scenario_script(root / "scenario.json"),
            capture_output=True, text=True, timeout=10)
        assert (result.returncode == 0) == success, result.stdout + result.stderr

    # An interrupted Companion replacement must reach Core recovery on the next
    # simulator run. No other .old files belong to this storage protocol.
    part = state / "incoming.part"
    meta = state / "incoming.part.meta"
    old_part = state / "incoming.part.old"
    old_meta = state / "incoming.part.meta.old"
    identity = f"{len(data)}:{hashlib.sha256(data).hexdigest()}".encode()
    old_meta.write_bytes(identity)
    old_part.write_bytes(data[:100])
    part.write_bytes(b"")
    direct(store, True)
    assert part.read_bytes() == data[:100] and meta.read_bytes() == identity
    assert not old_meta.exists() and not old_part.exists()
    part.unlink()
    meta.unlink()
    for name in ("incoming.part.old.tmp", "incoming.part.meta.old.tmp", "epoch.old",
                 "last-sync.bin.old"):
        extra = state / name
        extra.write_bytes(b"foreign")
        direct(store, False)
        assert extra.read_bytes() == b"foreign"
        extra.unlink()

    removal = state / "example.removing"
    removal.write_bytes(b"interrupted removal")
    direct(store, True)
    assert not removal.exists()
    assert foreign.read_bytes() == b"keep"
    unowned = root / "unowned"
    (unowned / state.name).mkdir(parents=True)
    direct(unowned, False)
    assert not list((unowned / state.name).iterdir())
    for name in ("notes.tmp", "a" * 63 + ".r.tmp", "A" * 64 + ".r.tmp",
                 "a" * 64 + ".r", "a" * 64 + ".r.tmp.tmp"):
        unexpected = state / name
        unexpected.write_bytes(b"foreign")
        run(restored, store, success=False)
        assert unexpected.read_bytes() == b"foreign"
        unexpected.unlink()
    marker = state / ".owner"
    signature = marker.read_bytes()
    marker.write_bytes(b"invalid")
    direct(store, False)
    marker.write_bytes(signature)
    if sys.platform != "win32":
        link = root / "link"
        link.symlink_to(store, target_is_directory=True)
        run(restored, link, success=False)
        (unowned / state.name).rmdir()
        (unowned / state.name).symlink_to(state, target_is_directory=True)
        direct(unowned, False)
        alias = state / "settings.bin.tmp"
        alias.symlink_to(foreign)
        direct(store, False)
        alias.unlink()
        alias.hardlink_to(foreign)
        direct(store, False)
        alias.unlink()
    run(restored, store)
    assert foreign.read_bytes() == b"keep"
    run({"steps": [{"op": "expect_text", "text": "Count: 999"}]}, success=False)
    run({"steps": [{"op": "suspend"}, {"op": "input", "kind": "press", "expect": 13},
        {"op": "resume"}]})
    for invalid in ({"steps": []}, {"steps": [{"op": "advance", "ms": True}]},
        {"steps": [{"op": "advance", "ms": 86400001}]},
        {"steps": [{"op": "input", "kind": "injected"}]},
        {"steps": [{"op": "reboot", "unknown": 1}]},
        {"steps": [{"op": "expect_text", "text": "x" * 193}]}):
        path = root / "invalid.json"; path.write_text(json.dumps(invalid))
        try: scenario_script(path)
        except ValueError: pass
        else: raise AssertionError("malformed scenario accepted")
    for field, value in (("app_api", True), ("app_api", 2)):
        invalid = copy.deepcopy(project); invalid["components"][0][field] = value
        try: compile_project(invalid, project_path.parent)
        except ValueError: pass
        else: raise AssertionError("invalid app API version accepted")
    for name in ("../../escape", "bad name", "indicator"):
        invalid = copy.deepcopy(project); invalid["components"][0]["ui"][2]["id"] = name
        try: compile_project(invalid, project_path.parent)
        except ValueError: pass
        else: raise AssertionError("invalid or duplicate node ID accepted")
print("Core scenarios, persistent counter, restart, reboot and schema validation: passed")
