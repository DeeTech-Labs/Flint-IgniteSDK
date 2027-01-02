"""Exercise manual clock ownership and compare both localized views to the shipped frames."""
from pathlib import Path
import subprocess
import sys

from PIL import Image

from generated_paths import ROOT
from spark_colors import alternate, check_ink

runner, factory, output = sys.argv[1:]
subprocess.run([runner, factory, output], check=True)
with alternate(factory, output) as (_, copy, frames):
    subprocess.run([runner, copy, frames], check=True)

for lang in ("ru", "en"):
    for page in ("manual-time", "manual-confirm"):
        with Image.open(Path(output) / f"{lang}-{page}.ppm") as actual, \
                Image.open(ROOT / "docs" / lang / f"{page}.png") as reference:
            assert actual.size == reference.size == (280, 240)
            assert actual.tobytes() == reference.convert("RGB").tobytes(), (lang, page)
    check_ink(output, lang + "-manual-time", (112, 56, 194, 114), "background", "accent")
    check_ink(output, lang + "-manual-confirm", (14, 113, 266, 168), "background", "accent")
