import json
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CHECK, RUN = sys.argv[1:]
sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project
from build_package import HEADER, package_digest

with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    project = json.loads((ROOT / "examples/flappy-bird/project.json").read_text())
    (root / "main.lua").write_bytes((ROOT / "examples/flappy-bird/main.lua").read_bytes())
    package = root / "game.ignit"
    def check(success):
        package.write_bytes(compile_project(project, root))
        result = subprocess.run([CHECK, str(package)], capture_output=True, text=True, timeout=5)
        assert (result.returncode == 0) == success, result.stderr
    check(True)
    canonical = package.read_bytes()
    source = (root / "main.lua").read_text(encoding="utf-8").encode("utf-8")
    (root / "main.lua").write_bytes(source.replace(b"\n", b"\r\n"))
    assert compile_project(project, root) == canonical, "Lua package depends on host line endings"
    (root / "main.lua").write_bytes(source)
    results = []
    for i in range(2):
        image = root / f"game{i}.ppm"
        result = subprocess.run([RUN, str(package), "120", "24", str(image)],
                                capture_output=True, text=True, check=True, timeout=5)
        report = json.loads(result.stdout)
        assert 0 < report["lua_peak_bytes"] <= 32768
        assert image.read_bytes().startswith(b"P6\n280 240\n255\n")
        results.append(report)
    assert results[0] == results[1], "simulation must be deterministic"
    cursor = 262144
    component = project["components"][0]
    (root / "main.lua").write_text("""
        local s = 'AЯ€🙂'
        local p = 1
        local expected = {'A','Я','€','🙂'}
        for i=1,4 do
            local c,n = ignite.utf8_next(s,p)
            if c ~= expected[i] or n ~= p+i then return false end
            p = n
        end
        if ignite.utf8_next(s,p) ~= nil then return false end
        return {update=function() end}
    """, encoding="utf-8")
    component.update(app_api=1, capabilities=65 | cursor)
    check(True)
    valid = package.read_bytes()
    for lang in ("ru", "en"):
        subprocess.run([RUN, package, "1", "0", image, "--locale", lang],
                       check=True, timeout=5)
    component["type"] = "watchface"
    check(True)
    component["type"] = "app"
    # Recompute the digest of the envelope so the manifest reader itself must reject missing bits.
    mask = struct.pack("<Q", cursor | 193)
    assert valid.count(mask) == 1
    for bit in (64, 128):
        data = bytearray(valid.replace(mask, struct.pack("<Q", (cursor | 193) ^ bit)))
        data[HEADER.size - 32:HEADER.size] = package_digest(data)
        package.write_bytes(data)
        result = subprocess.run([CHECK, package], capture_output=True, text=True, timeout=5)
        assert result.returncode == 1 and "invalid_package" in result.stderr, result

    service = dict(component, type="service", permissions=["app.background.execute"])
    del service["ui"]
    for bad in (dict(component, app_api=0), dict(component, capabilities=cursor | 1),
                {k: v for k, v in component.items() if k != "logic"}, service):
        try:
            compile_project(dict(project, components=[bad]), root)
        except ValueError as error:
            assert "CapUtf8Cursor" in str(error), error
        else:
            raise AssertionError("invalid cursor declaration accepted")
    component["capabilities"] = 65
    check(False)  # No cursor even with app_api.
    del component["app_api"]
    for source in ("while true do end", "return {}", "io.open('x')",
                   "return {update=function() while true do end end}",
                   "local t={}; for i=1,100000 do t[i]=i end"):
        (root / "main.lua").write_text(source)
        check(False)
    project["components"][0]["capabilities"] = 1
    try: compile_project(project, root)
    except ValueError: pass
    else: raise AssertionError("missing Lua capability accepted")
    project["components"][0]["capabilities"] = 65
    for includes in (["../outside.lua"], "main.lua", ["main.lua"] * 9, [None]):
        project["components"][0]["logic"]["includes"] = includes
        try: compile_project(project, root)
        except (ValueError, TypeError): pass
        else: raise AssertionError("invalid Lua includes accepted")
    project["components"][0]["logic"].pop("includes")
    project["components"][0]["logic"]["path"] = "../outside.lua"
    try: compile_project(project, root)
    except ValueError: pass
    else: raise AssertionError("logic escaped project")
print("Lua package compilation, deterministic simulation and invalid-code rejection: passed")
