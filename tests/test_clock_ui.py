"""Run a clock service against fresh Core storage and the generated factory."""
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

root = Path(__file__).resolve().parents[1]
(root / "temp").mkdir(exist_ok=True)
runner, factory, previews, app, *screens = sys.argv[1:]
with tempfile.TemporaryDirectory(dir=root / "temp") as directory:
    subprocess.run([runner, directory, factory, previews], check=True, timeout=40)

for language in ("ru", "en"):
    for screen in screens:
        preview = Path(previews) / f"{language}-{screen}.ppm"
        documented = root / "docs" / language / f"{app}-{screen}.png"
        with Image.open(preview) as actual, Image.open(documented) as expected:
            if actual.size != expected.size or actual.tobytes() != expected.convert("RGB").tobytes():
                raise AssertionError(f"Rendered {preview} differs from {documented}")
