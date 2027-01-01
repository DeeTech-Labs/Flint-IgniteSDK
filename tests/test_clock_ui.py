"""Run a clock service against fresh Core storage and the generated factory."""
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageChops

from generated_paths import EXAMPLES_DIR
from spark_colors import alternate, check_ink

root = Path(__file__).resolve().parents[1]
(root / "temp").mkdir(exist_ok=True)
runner, factory, previews, app, *screens = sys.argv[1:]
extra = [EXAMPLES_DIR / "timer/sample.ignit"] if app == "timer" else []
with tempfile.TemporaryDirectory(dir=root / "temp") as directory:
    subprocess.run([runner, directory, factory, previews, *extra], check=True, timeout=40)

with alternate(factory, previews) as (store, copy, output):
    subprocess.run([runner, store, copy, output, *extra], check=True, timeout=40)

for language in ("ru", "en"):
    check_ink(previews, language + "-back-pressed", (14, 10, 52, 48), "accent", "pressed")
    check_ink(previews, language + "-ring", (144, 168, 268, 221), "background", "accent")
    initial = "existing" if app == "alarms" else "ready"
    with (Image.open(Path(previews) / f"{language}-{initial}.ppm") as idle,
          Image.open(Path(previews) / f"{language}-back-pressed.ppm") as down,
          Image.open(Path(previews) / f"{language}-back-cancelled.ppm") as cancelled):
        assert ImageChops.difference(idle, down).getbbox() == (14, 10, 52, 48)
        assert not ImageChops.difference(idle, cancelled).getbbox()
    for screen in screens:
        preview = Path(previews) / f"{language}-{screen}.ppm"
        documented = root / "docs" / language / f"{app}-{screen}.png"
        with Image.open(preview) as actual, Image.open(documented) as expected:
            if actual.size != expected.size or actual.tobytes() != expected.convert("RGB").tobytes():
                raise AssertionError(f"Rendered {preview} differs from {documented}")
