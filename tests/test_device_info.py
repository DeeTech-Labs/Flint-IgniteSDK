"""Verify installed Device Info, native overflow and documented simulator captures."""
import json
import subprocess
import sys
import tempfile
from itertools import groupby
from pathlib import Path

from PIL import Image, ImageChops

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
from compile_ignite import compile_project

binary, factory, package, directory, simulator = sys.argv[1:]
example = root / "examples" / "device-info"
project = json.loads((example / "project.json").read_text(encoding="utf-8"))
permissions = project["components"][0]["permissions"]
permissions.remove("system.locale.read")
permissions.remove("system.settings.read")
try:
    compile_project(project, example)
except ValueError as error:
    assert "CapPreferenceEvents" in str(error), error
else:
    raise AssertionError("accepted preference events without a matching read permission")

output = Path(directory)
output.mkdir(parents=True, exist_ok=True)
(root / "temp").mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=root / "temp") as store:
    subprocess.run([binary, store, factory, package, output], check=True, timeout=30)

for lang in ("ru", "en"):
    preview = output / f"{lang}.ppm"
    result = subprocess.run([simulator, package, "1", "0", preview, "--locale", lang],
                            check=True, text=True, capture_output=True, timeout=10)
    assert 0 < json.loads(result.stdout)["lua_peak_bytes"] <= 31 * 1024
    with Image.open(preview) as actual, Image.open(root / "docs" / lang / "device-info.png") as expected:
        assert actual.size == (280, 240)
        assert actual.tobytes() == expected.convert("RGB").tobytes()

    with Image.open(output / f"{lang}-long.ppm") as frame:
        # All 64 hex characters remain in the binding. The stock Body font
        # must paint three distinct low dots, without clipping at either side.
        strip = frame.crop((0, 153, 280, 174))
        ink = ImageChops.difference(strip, Image.new("RGB", strip.size, frame.getpixel((0, 0))))
        left, _, right, bottom = ink.getbbox()
        assert 17 <= left < 32 and 248 <= right <= 263
        columns = [ink.crop((x, 0, x + 1, 21)).getbbox() for x in range(left, right)]
        runs = [list(group) for filled, group in groupby(columns, bool) if filled]
        assert len(runs) > 3
        for dot in runs[-3:]:
            assert 1 <= len(dot) <= 4
            assert all(box[1] >= bottom - 3 and box[3] == bottom for box in dot)
