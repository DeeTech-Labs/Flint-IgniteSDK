"""Compare rendered touch navigation with the public keyboard scenario and guide."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

from PIL import Image

binary, factory, package, output, runner = sys.argv[1:]
root = Path(__file__).resolve().parents[1]
output = Path(output)
scenario = root / "examples/multi-screen/scenario.json"
with tempfile.TemporaryDirectory(dir=root / "temp") as store:
    subprocess.run([binary, store, factory, package, output], check=True, timeout=20)

for lang in ("ru", "en"):
    image = output / f"{lang}-scenario.ppm"
    result = subprocess.run([sys.executable, "-B", root / "tools/ignite.py", "run", package,
                             "--locale", lang, "--runner", runner, "--scenario", scenario,
                             "--image", image], check=True, text=True, capture_output=True, timeout=20)
    report = json.loads(result.stdout)
    assert report["frames"] == len(json.loads(scenario.read_text(encoding="utf-8"))["steps"])
    assert 0 < report["lua_peak_bytes"] <= 32768
    for view, reference in (("list-1", image), ("list-2", root / "docs" / lang / "multi-screen.png"),
                            ("detail-2", root / "docs" / lang / "multi-screen-detail.png")):
        with Image.open(output / f"{lang}-{view}.ppm") as actual, Image.open(reference) as expected:
            assert actual.size == expected.size == (280, 240)
            assert actual.tobytes() == expected.convert("RGB").tobytes(), (lang, view)
