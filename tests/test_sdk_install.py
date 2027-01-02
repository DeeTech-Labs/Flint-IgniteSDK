"""Prove that a relocated SDK works without its source checkout or Flare."""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageChops

from generated_paths import EXAMPLES_DIR, FACTORY_DIR, ROOT

build = Path(sys.argv[1]).resolve()
cmake = sys.argv[2]
configuration = sys.argv[3] if len(sys.argv) > 3 else "Debug"


def run(*args):
    return subprocess.run(list(map(str, args)), check=True, capture_output=True, text=True)


def check_sensor_frame(frame, expected_hash):
    # Recover RGB565 from the PPM and apply the same R5 + 3 px margin as spark_screen.h.
    pixels = frame.tobytes()
    words = [(r >> 3) << 11 | (g >> 2) << 5 | (b >> 3)
             for r, g, b in zip(pixels[::3], pixels[1::3], pixels[2::3])]
    digest = 2166136261
    for word in words:
        for byte in (word >> 8, word & 255):
            digest = ((digest ^ byte) * 16777619) & 0xffffffff
    assert digest == expected_hash
    background = words[0]
    for y in range(43):
        for x in range(43):
            if (43 - x) ** 2 + (43 - y) ** 2 > 40 ** 2:
                for py in (y, 239 - y):
                    for px in (x, 279 - x):
                        assert words[py * 280 + px] == background, (px, py)
    for top, bottom in ((28, 52), (60, 118), (124, 152), (164, 192)):
        assert any(pixel != background for pixel in words[top * 280:bottom * 280]), top


def sensor_cycles(initial, probe=False):
    """Keep one foreground instance across slow and between-tick grant changes."""
    steps = list(initial)
    grant = {"op": "permission", "permission": "sensors.temperature", "enabled": True}
    change = {"op": "sensor_value", "source": 1, "channel": "temperature"}
    last = 23.5
    for index, mode in enumerate(("press", "silent", "fast") * 3):
        steps.extend([dict(grant, enabled=False), dict(change, x=99.5)])
        if mode == "press":
            steps.append({"op": "input", "kind": "press"})
        if mode != "fast":
            steps.extend([
                {"op": "advance", "ms": 6000},
                {"op": "expect_text", "text": "Permission denied (5)"},
                {"op": "expect_text", "text": str(last)},
            ])
            if probe:
                steps.append({"op": "expect_text", "text": f"Drops: {index + 1}"})
        last = 31.5 + index
        steps.extend([
            grant, dict(change, x=last),
            {"op": "advance", "ms": 6000 if mode == "fast" else 1000},
            {"op": "advance", "ms": 1000},
            {"op": "expect_text", "text": str(last)},
            {"op": "expect_text", "text": "OK (0)"},
        ])
        if probe:
            steps.extend([
                {"op": "expect_text", "text": f"Drops: {index + 2}"},
                {"op": "input", "kind": "press", "value": 42},
                {"op": "expect_text", "text": "free=7"},
            ])
    return steps


with tempfile.TemporaryDirectory(prefix="ignite installed ") as directory:
    root = Path(directory).resolve()
    prefix = root / "sdk"
    run(cmake, "--install", build, "--prefix", prefix, "--config", configuration)
    sdk = prefix / "bin/ignite"
    if os.name != "nt":
        link = root / "ignite"
        link.symlink_to(sdk)
        sdk = link
    doctor = json.loads(run(sys.executable, sdk, "doctor", "--json").stdout)
    assert doctor["ok"] and doctor["mode"] == "installed"
    assert doctor["checks"]["preview"]["ok"]
    run(sys.executable, sdk, "init", root / "clock", "--id", "demo.clock", "--publisher", "demo")
    project = json.loads((root / "clock/project.json").read_text(encoding="utf-8"))
    assert project["components"][0]["role"] == "clock"
    report = json.loads(run(sys.executable, sdk, "build", root / "clock/project.json",
                            root / "clock.ignit").stdout)
    assert report["runtime_compatible"] and not report["device_fit_verified"]
    run(sys.executable, sdk, "check", root / "clock.ignit")
    # Exercise the installed tools from a separate directory with no checkout on PYTHONPATH.
    env = os.environ.copy()
    env.pop("PYTHONPATH", None)
    command = [sys.executable, "-B", "-S", sdk, "inspect", "clock.ignit", "--json"]
    inspected = json.loads(subprocess.check_output(command, cwd=root, env=env))
    assert inspected["ok"] and inspected["id"] == report["id"]
    assert inspected["package_bytes"] == report["package_bytes"]
    assert inspected["components"][0]["type_name"] == "watchface"
    limited = subprocess.run([*command, "--max-package-bytes", "0"], cwd=root, env=env,
                             capture_output=True)
    assert limited.returncode == 1 and json.loads(limited.stdout)["exceeded"] == ["package_bytes"]
    image = root / "clock.ppm"
    preview = json.loads(run(sys.executable, sdk, "run", root / "clock.ignit",
                             "--time", "12:34", "--locale", "ru", "--image", image).stdout)
    assert preview["pixel_hash"] == 937573920 and preview["lua_peak_bytes"] == 0
    assert image.read_bytes().startswith(b"P6\n280 240\n255\n")
    # On POSIX exercise the installed script through a PATH symlink outside bin.
    # Windows uses the documented Python entry point for the extensionless script.
    environment = dict(os.environ)
    environment["PATH"] = os.pathsep.join([str(root), str(prefix / "bin"), os.environ["PATH"]])
    command = ["ignite"] if os.name != "nt" else [sys.executable, str(sdk)]

    def installed(*args, cwd=root):
        return subprocess.run([*command, *args], check=True, capture_output=True,
                              text=True, cwd=cwd, env=environment).stdout

    assert json.loads(installed("doctor", "--json"))["ok"]
    inputs = ["clock.ignit", "--time", "12:34", "--locale", "ru"]
    profile = json.loads(installed("profile", *inputs))
    assert profile["pixel_hash"] == preview["pixel_hash"]
    assert profile["metrics"]["paint_count"] == 1 and not profile["scripted"]
    installed("profile", *inputs, "--output", "sample.json")
    diff = json.loads(installed("profile-diff", "sample.json", "sample.json"))
    assert not any(diff["delta"].values()) and not diff["pixel_hash_changed"]
    runner = "ignite-run" if os.name != "nt" else str(prefix / "bin/ignite-run.exe")
    native = subprocess.run([runner, "clock.ignit", "120", "0", "-", "--profile",
                             "--time", "12:34", "--locale", "ru"], check=True,
                            capture_output=True, text=True, cwd=root, env=environment)
    assert json.loads(native.stdout)["pixel_hash"] == preview["pixel_hash"]
    assert not (root / "-").exists()

    # Every Spark guide and project must be usable after relocation.
    data = prefix / "share/FlintIgniteSDK"
    with_lua = doctor["simulator"]["lua"]
    expected = set()
    for source in (ROOT / "system").glob("*.json"):
        assert source.read_bytes() == (data / "system" / source.name).read_bytes()
        project = json.loads(source.read_text(encoding="utf-8"))
        if with_lua or not any("logic" in item for item in project["components"]):
            expected.add(source.stem + ".ignit")
    assert ("alarms.ignit" in expected) == with_lua
    assert ("timer.ignit" in expected) == with_lua
    assert ("calendar.ignit" in expected) == with_lua
    assert {"clock.ignit", "watchfaces.ignit", "status.ignit"} <= expected
    assert {p.name for p in (data / "factory").glob("*.ignit")} == expected
    storage = json.loads(subprocess.check_output(
        [sys.executable, "-B", "-S", sdk, "storage", "--factory", data / "factory", "--json"],
        cwd=root, env=env))
    assert storage["complete"] and len(storage["packages"]) == len(expected)
    assert storage["roots"]["factory"]["total"] == sum(
        (data / "factory" / name).stat().st_size for name in expected)
    for name in expected:
        assert (data / "factory" / name).read_bytes() == (FACTORY_DIR / name).read_bytes()
    examples = data / "examples"
    assert (data / "docs/spark-ui.png").is_file()
    apps = ("calculator", "calendar", "stopwatch", "timer", "world-clock", "device-info", "multi-screen", "notes")
    for language in ("en", "ru"):
        for guide in (*apps, "hello-world", "visual-examples", "watchfaces", "ui-layout", "alarms", "system-timer", "system-calendar"):
            page = data / "docs" / language / (guide.upper() + ".md")
            for link in re.findall(r"\]\(([^)]+)\)", page.read_text(encoding="utf-8")):
                assert (page.parent / link).is_file(), (page, link)
    # Build from relocated sources and compare the final RGB bytes with the installed guides.
    for name in ("counter", "icons", "text-layout", "sensors", "thermometer-service", "pc-monitor"):
        source = examples / name
        package = root / (name + ".ignit")
        scenario = source / "scenario.json"
        reference = data / "docs/en" / ("icons-example.png" if name == "icons" else name + ".png")
        assert (source / "project.json").is_file() and not (source / "sample.ignit").exists()
        if name == "icons":
            for asset in ("main.png", "mask.png", "light.png", "dark.png"):
                assert (source / asset).read_bytes() == (ROOT / "examples/icons" / asset).read_bytes()
        assert reference.read_bytes() == (ROOT / "docs/en" / reference.name).read_bytes()
        options = ["--component", "main"]
        if name == "thermometer-service":
            for script in ("service.lua", "shared.lua"):
                assert (source / script).is_file()
        if name not in ("icons", "pc-monitor"):
            assert scenario.is_file() and (source / "main.lua").is_file()
            if not with_lua:
                continue
            options.extend(["--scenario", scenario])
        installed("build", source / "project.json", package)
        assert package.read_bytes() == (EXAMPLES_DIR / name / "sample.ignit").read_bytes()
        result = json.loads(installed("run", package, "--image", image, *options))
        if name in ("sensors", "thermometer-service"):
            assert result["sensor_simulation"] and result["background_simulation"]
        if name == "pc-monitor":
            assert not result["sensor_simulation"] and result["lua_peak_bytes"] == 0
        with Image.open(image) as frame, Image.open(reference) as guide:
            assert guide.format == "PNG" and guide.mode == "RGB"
            assert frame.size == guide.size == (280, 240)
            assert frame.tobytes() == guide.tobytes(), name
            assert any(lo != hi for lo, hi in frame.getextrema()), f"Blank preview for {name}"
            if name == "sensors":
                check_sensor_frame(frame, result["pixel_hash"])
        if name == "sensors":
            assert package.read_bytes() == (ROOT / "examples/sensors/sample.ignit").read_bytes()
            # Replay the granted portion in fresh storage to inspect the intermediate frame.
            steps = json.loads(scenario.read_text(encoding="utf-8"))["steps"]
            revoke = next(i for i, step in enumerate(steps)
                          if step["op"] == "permission" and not step["enabled"])
            reading = root / "reading.json"
            reading.write_text(json.dumps({"steps": steps[:revoke]}), encoding="utf-8")
            hashes = {result["pixel_hash"]}
            for options in (["--frames", "1"], ["--scenario", reading]):
                phase = json.loads(installed("run", package, "--image", image, *options))
                with Image.open(image) as frame:
                    check_sensor_frame(frame, phase["pixel_hash"])
                hashes.add(phase["pixel_hash"])
            assert len(hashes) == 3

            # First run the shipped package, then a test-only copy that counts
            # callbacks and measures free slots in the real eight-slot broker.
            reading.write_text(json.dumps({"steps": sensor_cycles(steps[:revoke])}), encoding="utf-8")
            restored = json.loads(installed("run", package, "--image", image, "--scenario", reading))
            with Image.open(image) as frame:
                check_sensor_frame(frame, restored["pixel_hash"])
            assert json.loads((source / "project.json").read_text(encoding="utf-8"))["version"] == 3
            probe = root / "sensor-probe"
            shutil.copytree(source, probe)
            script = probe / "main.lua"
            script.write_text("local function example()\n" + script.read_text(encoding="utf-8") + """
end
local app = example()
local event, sensor, deliveries = app.event, app.sensor, 0
app.sensor = function(id, sample, code, drops, finished)
    sensor(id, sample, code, drops, finished)
    deliveries = deliveries + 1
    ignite.value('drops', deliveries)
end
app.event = function(kind, value)
    if kind ~= 'press' or value ~= 42 then return event(kind, value) end
    local slots = {}
    for i = 1, 8 do
        local handle, code = ignite.sensors.subscribe(0, 1, 5000)
        if code == 9 then break end
        if code ~= 0 then return end
        slots[i] = handle
    end
    for i = 1, #slots do ignite.sensors.unsubscribe(slots[i]) end
    ignite.value('status', 'free=' .. #slots)
end
return app
""", encoding="utf-8")
            instrumented = root / "sensor-probe.ignit"
            installed("build", probe / "project.json", instrumented)
            reading.write_text(json.dumps({"steps": sensor_cycles(steps[:revoke], probe=True)}),
                               encoding="utf-8")
            installed("run", instrumented, "--image", image, "--scenario", reading)

            # The cache can change between subscription deliveries. A press reads it
            # immediately, and a later failed delivery must preserve the last value.
            reading.write_text(json.dumps({"steps": steps[:revoke] + [
                {"op": "sensor_value", "source": 1, "channel": "temperature", "x": -3.5},
                {"op": "sensor_state", "source": 1, "status": 2},
                {"op": "advance", "ms": 100},
                {"op": "expect_text", "text": "23.5"},
                {"op": "input", "kind": "press"},
                {"op": "expect_text", "text": "-3.5"},
                {"op": "expect_text", "text": "OK (0)"},
                {"op": "sensor_state", "source": 1, "status": 4, "reason": 11},
                {"op": "advance", "ms": 5000},
                {"op": "expect_text", "text": "Unavailable (7)"},
                {"op": "expect_text", "text": "-3.5"},
            ]}), encoding="utf-8")
            failed = json.loads(installed("run", package, "--image", image, "--scenario", reading))
            with Image.open(image) as frame:
                check_sensor_frame(frame, failed["pixel_hash"])

    for name in ("calculator", "calendar"):
        assert (examples / name / "Lato-LICENSE.txt").read_bytes() == (
            data / "third_party/Lato/Lato-LICENSE.txt").read_bytes()

    faces = sorted(examples.glob("face-*/project.json"))
    assert len(faces) == 10
    for source in [*faces, *(examples / name / "project.json" for name in (*apps, "hello-world"))]:
        name = source.parent.name
        package = root / (name + ".ignit")
        sample = source.parent / "sample.ignit"
        supported = not (source.parent / "main.lua").exists() or doctor["simulator"]["lua"]
        assert sample.is_file() == supported, name
        if name == "hello-world":
            # The installed SDK may be read-only. Follow the tutorial in a private workspace.
            workspace = root / "My Hello World"
            (workspace / "build").mkdir(parents=True)
            original = source.read_bytes()
            local = workspace / "project.json"
            shutil.copyfile(source, local)
            package = workspace / "build/hello.ignit"
            installed("build", "project.json", "build/hello.ignit", cwd=workspace)
            assert package.read_bytes() == sample.read_bytes()
        elif supported:
            installed("build", source, package)
            assert sample.read_bytes() == package.read_bytes(), name
        else:
            # The compiler still works when the installed validator rejects Lua.
            run(sys.executable, sdk.resolve().parent / "compile_ignite.py", source, package)
        assert package.read_bytes() == (EXAMPLES_DIR / name / "sample.ignit").read_bytes(), name
        if name == "hello-world":
            def greeting():
                return json.loads(installed("run", "build/hello.ignit", "--image",
                                            "build/hello.ppm", cwd=workspace))

            result = greeting()
            frame_path = workspace / "build/hello.ppm"
            assert result["lua_peak_bytes"] == 0
            assert result["pixel_hash"] == 100830582
            assert frame_path.read_bytes().startswith(b"P6\n280 240\n255\n")
            # Both guides use this installed PNG. Close the PPM before the next CLI run on Windows.
            with Image.open(frame_path) as frame, Image.open(data / "docs/en/hello-world.png") as guide:
                assert guide.format == "PNG" and guide.size == frame.size == (280, 240)
                assert guide.convert("RGBA").getchannel("A").getextrema() == (255, 255)
                changed = ImageChops.difference(frame, guide.convert("RGB")).getbbox()
                assert changed is None, f"Installed Hello World PNG differs from the CLI frame at {changed}"
            local.write_bytes(original.replace(b"Hello World!", b"Hello Spark!"))
            installed("build", "project.json", "build/hello.ignit", cwd=workspace)
            assert greeting()["pixel_hash"] != result["pixel_hash"]
            assert source.read_bytes() == original
        if name not in apps:
            continue
        scenario = source.parent / "scenario.json"
        assert scenario.is_file() and (source.parent / "main.lua").is_file(), name
        if not supported:
            continue
        result = json.loads(installed("run", sample, "--image", image, "--scenario", scenario))
        assert 0 < result["lua_peak_bytes"] <= 32768
        if name == "calendar":
            month = root / "month.json"
            month.write_text(json.dumps({"steps": [
                {"op": "expect_text", "text": "Январь 2025"},
                {"op": "expect_text", "text": "Сегодня · 01.01"}]}), encoding="utf-8")
            dated = json.loads(installed("run", sample, "--time", "12:34", "--locale", "ru",
                                         "--scenario", month, "--image", image))
            assert dated["pixel_hash"] != result["pixel_hash"]

    consumer = root / "consumer"
    consumer.mkdir()
    (consumer / "CMakeLists.txt").write_text('''cmake_minimum_required(VERSION 3.21)
project(SDKConsumer LANGUAGES CXX)
find_package(FlintPlatform 1.0 EXACT CONFIG REQUIRED)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE Flint::Platform)
''')
    (consumer / "main.cpp").write_text('''#include <flint/runtime.h>
int main() { flint::Runtime runtime; return int(runtime.stop()); }
''')
    with tempfile.TemporaryDirectory(prefix="sdk-consumer-", dir=build) as binary:
        run(cmake, "-S", consumer, "-B", binary, f"-DCMAKE_PREFIX_PATH={prefix}")
        run(cmake, "--build", binary, "--config", configuration, "--parallel", "1")
