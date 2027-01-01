"""Prove that a relocated SDK works without its source checkout or Flare."""
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

build = Path(sys.argv[1]).resolve()
cmake = sys.argv[2]
configuration = sys.argv[3] if len(sys.argv) > 3 else "Debug"


def run(*args):
    return subprocess.run(list(map(str, args)), check=True, capture_output=True, text=True)


with tempfile.TemporaryDirectory(prefix="ignite installed ") as directory:
    root = Path(directory)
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
    report = json.loads(run(sys.executable, sdk, "build", root / "clock/project.json",
                            root / "clock.ignit").stdout)
    assert report["runtime_compatible"] and not report["device_fit_verified"]
    run(sys.executable, sdk, "check", root / "clock.ignit")
    image = root / "clock.ppm"
    preview = json.loads(run(sys.executable, sdk, "run", root / "clock.ignit",
                             "--time", "12:34", "--locale", "ru", "--image", image).stdout)
    assert preview["pixel_hash"] == 937573920 and preview["lua_peak_bytes"] == 0
    assert image.read_bytes().startswith(b"P6\n280 240\n255\n")
    data = prefix / "share/FlintIgniteSDK"
    for language in ("en", "ru"):
        assert (data / "docs" / language / "timer.png").is_file()
        for suffix in (".png", "-unset.png"):
            assert (data / "examples/calendar" / (language + suffix)).is_file()
    assert (data / "examples/calendar/Lato-LICENSE.txt").is_file()
    assert (data / "examples/calendar/Lato-Calendar.ttf").is_file()
    for name in ("calendar", "timer"):
        example = data / "examples" / name
        for filename in ("project.json", "main.lua", "scenario.json"):
            assert (example / filename).is_file()
        sample = example / "sample.ignit"
        assert sample.is_file() == doctor["simulator"]["lua"]
        if not sample.is_file():
            continue
        compiled = root / (name + ".ignit")
        run(sys.executable, sdk, "build", example / "project.json", compiled)
        assert compiled.read_bytes() == sample.read_bytes()
        result = json.loads(run(sys.executable, sdk, "run", sample, "--image", image,
                                 "--scenario", example / "scenario.json").stdout)
        assert 0 < result["lua_peak_bytes"] <= 32768
        if name == "calendar":
            month = root / "month.json"
            month.write_text(json.dumps({"steps": [
                {"op": "expect_text", "text": "Январь 2025"},
                {"op": "expect_text", "text": "Сегодня · 01.01"}]}), encoding="utf-8")
            dated = json.loads(run(sys.executable, sdk, "run", sample, "--time", "12:34",
                                    "--locale", "ru", "--scenario", month, "--image", image).stdout)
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
    run(cmake, "-S", consumer, "-B", root / "build", f"-DCMAKE_PREFIX_PATH={prefix}")
    run(cmake, "--build", root / "build", "--config", configuration)
