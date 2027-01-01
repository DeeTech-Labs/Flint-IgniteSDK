"""Run the packaged Timer in the SDK scenario runner and in the Spark input harness."""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageChops

from generated_paths import EXAMPLES_DIR, FACTORY_DIR, ROOT
from spark_colors import alternate, check_ink

sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project
from ignite import validate

validator, runner, harness, output = map(Path, sys.argv[1:])
source = ROOT / "examples/timer"
package = EXAMPLES_DIR / "timer/sample.ignit"
project = json.loads((source / "project.json").read_text(encoding="utf-8"))
assert compile_project(project, source) == package.read_bytes()
report = validate(package, validator)
assert report["id"] == "flint.timer" and report["components"] == [{"id": "main", "type": 1}]
assert report["declared_budget"] == {"internal_bytes": 49152, "external_bytes": 0, "instructions": 4096}
assert report["required_capabilities"] == 6337
assert {(p["id"], p["scope"]) for p in report["permissions"]} == {
    (name, "") for name in ("ui.render", "input.focused", "system.locale.read",
                             "time.monotonic", "time.timer.create", "audio.play")}
output.mkdir(parents=True, exist_ok=True)
scenario = subprocess.run([sys.executable, ROOT / "tools/ignite.py", "run", package,
                           "--runner", runner, "--scenario", source / "scenario.json",
                           "--image", output / "scenario.ppm"], check=True, stdout=subprocess.PIPE)
assert 0 < json.loads(scenario.stdout)["lua_peak_bytes"] <= 32768
with tempfile.TemporaryDirectory(dir=ROOT / "temp") as directory:
    subprocess.run([harness, directory, FACTORY_DIR, package, output], check=True)

# Keep the guides and the renderer in sync for each language.
for language in ("en", "ru"):
    with Image.open(output / f"{language}-ready.ppm") as ready, \
            Image.open(output / f"{language}-pressed.ppm") as pressed:
        assert ImageChops.difference(ready, pressed).getbbox() == (121, 166, 268, 212)
        enabled = ready.getpixel((34, 75))
        assert enabled == ready.getpixel((246, 75))
    for limit, x in (("minimum", 34), ("maximum", 246)):
        with Image.open(output / f"{language}-{limit}.ppm") as idle, \
                Image.open(output / f"{language}-{limit}-down.ppm") as down:
            assert idle.getpixel((x, 75)) != enabled
            assert idle.getpixel((280-x, 75)) == enabled
            assert not ImageChops.difference(idle, down).getbbox(), limit
    with Image.open(ROOT / "docs" / language / "timer.png") as guide:
        assert guide.size == (840, 240)
        for index, state in enumerate(("seconds", "running", "done")):
            expected = guide.crop((280 * index, 0, 280 * (index + 1), 240))
            with Image.open(output / f"{language}-{state}.ppm") as frame:
                assert ImageChops.difference(frame, expected).getbbox() is None, (language, state)

with alternate(FACTORY_DIR, output) as (store, factory, frames):
    subprocess.run([harness, store, factory, package, frames], check=True)
for lang in ("en", "ru"):
    check_ink(output, lang + "-ready", (121, 166, 268, 212), "background", "accent")
    check_ink(output, lang + "-pressed", (121, 166, 268, 212), "text", "pressed")
    check_ink(output, lang + "-reset-down", (12, 166, 113, 212), "text", "pressed")
    check_ink(output, lang + "-maximum", (224, 53, 268, 97), "muted", "surface")
    check_ink(output, lang + "-error", (16, 8, 130, 42), "text", "background")
