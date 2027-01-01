"""Exercise the same Spark gestures on a real installed Dusk face in both locales."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

from generated_paths import EXAMPLES_DIR, FACTORY_DIR, ROOT

runner, destination, lua = sys.argv[1:]
with tempfile.TemporaryDirectory(dir=ROOT / "temp") as directory:
    work = Path(directory)
    factory = FACTORY_DIR
    if lua == "0":
        factory = work / "factory"
        factory.mkdir()
        for provider in ("clock", "watchfaces", "status", "operations", "locale", "locale-ru", "theme"):
            shutil.copyfile(FACTORY_DIR / f"{provider}.ignit", factory / f"{provider}.ignit")
    for language in ("en", "ru"):
        output = Path(destination) / language
        subprocess.run([runner, work / language, factory, EXAMPLES_DIR / "face-dusk/sample.ignit",
                        output, language], check=True)
        documented = ROOT / "docs" / language / "chooser.png"
        with Image.open(output / "chooser.ppm") as actual, Image.open(documented) as expected:
            if actual.size != expected.size or actual.tobytes() != expected.convert("RGB").tobytes():
                raise AssertionError(f"Chooser frame differs from {documented}")
