"""Compile, replay and render the stopwatch with the SDK's own Core."""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

from spark_colors import alternate, check_ink

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project
from ignite import scenario_script

SOURCE = ROOT / "examples" / "stopwatch"
RUN, CHECK, TOUCH, FACTORY, PACKAGE, OUTPUT = map(Path, sys.argv[1:])


def run(*args, script=None):
    result = subprocess.run(args, input=script, capture_output=True, text=True,
                            encoding="utf-8", timeout=10)
    assert result.returncode == 0, result.stdout + result.stderr
    return result.stdout


def replay(root, name, scenario):
    image = OUTPUT / (name + ".ppm")
    report = json.loads(run(RUN, PACKAGE, "1", "0", image, "--scenario", root / name,
                            FACTORY, script=scenario_script(scenario)))
    with Image.open(image) as frame:
        assert frame.size == (280, 240)
        assert frame.getpixel((140, 120)) != frame.getpixel((0, 0))
    return report


project = json.loads((SOURCE / "project.json").read_text(encoding="utf-8"))
assert compile_project(project, SOURCE) == PACKAGE.read_bytes()
validation = json.loads(run(CHECK, PACKAGE))
assert validation["id"] == "flint.stopwatch" and validation["runtime_compatible"]
assert validation["declared_budget"] == dict(internal_bytes=49152, external_bytes=0, instructions=4096)
assert {item["id"] for item in validation["permissions"]} == {
    "ui.render", "input.focused", "storage.private", "system.locale.read",
    "time.monotonic", "time.timer.create",
}

OUTPUT.mkdir(exist_ok=True, parents=True)
(ROOT / "temp").mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=ROOT / "temp") as directory:
    root = Path(directory)
    scenario = SOURCE / "scenario.json"
    report = replay(root, "scenario", scenario)
    assert report["pixel_hash"] == replay(root, "repeat", scenario)["pixel_hash"]
    print(report)

    # A sub-frame interval is still timed. A throttled save must leave the earlier
    # snapshot intact, and an explicit retry after the Core cooldown must work.
    press = {"op": "input", "kind": "press"}
    save = {"op": "input", "kind": "hold"}
    retry = root / "retry.json"
    retry.write_text(json.dumps({"steps": [
        press, {"op": "advance", "ms": 19}, press, save,
        {"op": "expect_text", "text": "Saved"},
        press, {"op": "advance", "ms": 856}, press, save,
        {"op": "expect_text", "text": "Retry"},
        {"op": "restart"}, {"op": "expect_text", "text": ".01"},
        press, {"op": "advance", "ms": 856}, press, save,
        {"op": "reboot"}, {"op": "expect_text", "text": "Saved"},
        {"op": "expect_text", "text": ".87"}, {"op": "expect_error", "error": 0}
    ]}), encoding="utf-8")
    replay(root, "retry", retry)

    for language in ("ru", "en"):
        run(TOUCH, root / language, FACTORY, PACKAGE, OUTPUT, language)
        with Image.open(OUTPUT / language / "paused.ppm") as paused:
            with Image.open(ROOT / "docs" / language / "stopwatch.png") as reference:
                assert paused.size == reference.size == (280, 240)
                assert paused.tobytes() == reference.tobytes(), f"Changed {language} paused screen"

print("Stopwatch scenarios, private storage, touch and Spark rendering passed")

with alternate(FACTORY, OUTPUT) as (store, factory, frames):
    for lang in ("ru", "en"):
        run(TOUCH, store / lang, factory, PACKAGE, frames, lang)
        check_ink(OUTPUT, lang + "/save-down", (143, 10, 264, 48), "text", "pressed")
        check_ink(OUTPUT, lang + "/paused", (143, 10, 264, 48), "accent", "surface")
        check_ink(OUTPUT, lang + "/limit", (144, 170, 268, 220), "muted", "surface")
        check_ink(OUTPUT, lang + "/failed", (12, 8, 140, 48), "accent", "background")
