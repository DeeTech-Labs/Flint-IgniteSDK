"""Exercise installed Notes through the standalone scenario runner and Core."""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
from ignite import scenario_script
from spark_colors import alternate, check_ink

test, factory, package, output, runner = map(Path, sys.argv[1:])
output.mkdir(exist_ok=True, parents=True)
with tempfile.TemporaryDirectory(dir=root / "temp") as tmp:
    scenario = scenario_script(root / "examples/notes/scenario.json")
    run = subprocess.run([runner, package, "1", "0", output / "scenario.ppm", "--scenario",
                          Path(tmp) / "cli", factory], input=scenario, text=True,
                         capture_output=True, timeout=20)
    assert run.returncode == 0, run.stdout + run.stderr
    json.loads(run.stdout)
    subprocess.run([test, tmp, factory, package, output], check=True, timeout=45)
for lang in ("en", "ru"):
    with Image.open(output / lang / "example.ppm") as frame:
        assert frame.size == (280, 240)
        with Image.open(root / "docs" / lang / "notes.png") as guide:
            assert frame.tobytes() == guide.tobytes()

with alternate(factory, output) as (store, copy, frames):
    subprocess.run([test, store, copy, package, frames], check=True, timeout=45)
for lang in ("en", "ru"):
    full = (output / lang / "wide-editor.ppm").read_bytes()
    for name in ("limit-letter", "limit-space"):
        assert (output / lang / (name + ".ppm")).read_bytes() == full
    for row in range(4):
        y = 56 + 43 * row
        check_ink(output, lang + "/full", (25, y, 255, y + 38), "text", "surface")
    check_ink(output, lang + "/example", (144, 182, 264, 220), "accent", "background")
    check_ink(output, lang + "/confirm", (16, 182, 136, 220), "text", "background")

    # Each W advances 21 pixels. Check the entire row of glyphs, not just scene text.
    for name in ("spaced-editor", "spaced-reopen", "spaced-read", "spaced-delete"):
        with Image.open(output / lang / (name + ".ppm")) as image:
            if name in ("spaced-editor", "spaced-reopen"):
                lines = [(29, 7)]
            else:
                lines = [(90, 10), (111, 2)]
            for y, count in lines:
                band = image.crop((58 if y < 56 else 25, y, 255, y + 21))
                background = image.getpixel((0, 0))
                columns = [x for x in range(band.width)
                           if any(band.getpixel((x, j)) != background for j in range(band.height))]
                assert columns[-1] - columns[0] + 1 == 21 * count, (name, y)
