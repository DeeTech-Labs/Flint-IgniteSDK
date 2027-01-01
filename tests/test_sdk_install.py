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

    def installed(*args):
        return subprocess.run([*command, *args], check=True, capture_output=True,
                              text=True, cwd=root, env=environment).stdout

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
