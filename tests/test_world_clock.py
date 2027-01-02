"""Run World Clock against a clean Core store for each language."""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
from compile_ignite import compile_project

runner, factory, package, output = sys.argv[1:]
example = root / "examples" / "world-clock"
for missing in ("touch", "focus", "api", "lua"):
    project = json.loads((example / "project.json").read_text(encoding="utf-8"))
    app = project["components"][0]
    if missing == "touch":
        app["capabilities"] &= ~2048
    elif missing == "focus":
        app["permissions"].remove("input.focused")
    elif missing == "api":
        del app["app_api"]
    else:
        app["capabilities"] &= ~64
    try:
        compile_project(project, example)
    except ValueError as error:
        assert "CapTouchBounds" in str(error), error
    else:
        raise AssertionError(f"accepted touch bounds without {missing}")

with tempfile.TemporaryDirectory(dir=root / "temp") as storage:
    # Both source previews shared version 2. Only the second declared touch bounds.
    previous = json.loads((example / "project.json").read_text(encoding="utf-8"))
    previews = []
    for version, mask in ((2, 6339), (2, 71875), (3, 71875)):
        previous["version"] = version
        previous["components"][0]["capabilities"] = mask
        path = Path(storage) / f"preview-{version}-{mask}.ignit"
        path.write_bytes(compile_project(previous, example))
        previews.append(path)
    subprocess.run([runner, storage, factory, package, output, *previews], check=True, timeout=30)

for lang in ("ru", "en"):
    with Image.open(Path(output) / f"{lang}-list.ppm") as actual, Image.open(
        root / "docs" / lang / "world-clock.png"
    ) as expected:
        assert actual.size == (280, 240)
        assert actual.tobytes() == expected.convert("RGB").tobytes()
