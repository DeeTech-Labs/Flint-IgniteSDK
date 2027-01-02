"""Run World Clock against a clean Core store for each language."""
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

root = Path(__file__).resolve().parents[1]
runner, factory, package, output = sys.argv[1:]
with tempfile.TemporaryDirectory(dir=root / "temp") as storage:
    subprocess.run([runner, storage, factory, package, output], check=True, timeout=30)

for lang in ("ru", "en"):
    with Image.open(Path(output) / f"{lang}-list.ppm") as actual, Image.open(
        root / "docs" / lang / "world-clock.png"
    ) as expected:
        assert actual.size == (280, 240)
        assert actual.tobytes() == expected.convert("RGB").tobytes()
