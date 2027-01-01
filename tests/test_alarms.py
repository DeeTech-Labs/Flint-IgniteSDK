"""Run local alarm schedules against fresh Core storage and the generated factory."""
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageChops

from spark_colors import alternate, check_ink

root = Path(__file__).resolve().parents[1]
(root / "temp").mkdir(exist_ok=True)
runner, factory, previews = sys.argv[1:]
with tempfile.TemporaryDirectory(dir=root / "temp") as directory:
    subprocess.run([runner, directory, factory, previews], check=True, timeout=40)

with alternate(factory, previews) as (store, copy, output):
    subprocess.run([runner, store, copy, output], check=True, timeout=40)

for language in ("ru", "en"):
    check_ink(previews, language + "-back-pressed", (14, 10, 52, 48), "accent", "pressed")
    check_ink(previews, language + "-ring", (144, 168, 268, 221), "background", "accent")
    with Image.open(Path(previews) / f"{language}-existing.ppm") as idle, \
            Image.open(Path(previews) / f"{language}-back-pressed.ppm") as down, \
            Image.open(Path(previews) / f"{language}-back-cancelled.ppm") as cancelled:
        assert ImageChops.difference(idle, down).getbbox() == (14, 10, 52, 48)
        assert not ImageChops.difference(idle, cancelled).getbbox()
    for screen in ("edit", "ring"):
        preview = Path(previews) / f"{language}-{screen}.ppm"
        documented = root / "docs" / language / f"alarms-{screen}.png"
        with Image.open(preview) as actual, Image.open(documented) as expected:
            if actual.size != expected.size or actual.tobytes() != expected.convert("RGB").tobytes():
                raise AssertionError(f"Rendered {preview} differs from {documented}")
