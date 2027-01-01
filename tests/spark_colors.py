"""Probe Spark's stock interfaces with a different provider in an isolated test store."""
from contextlib import contextmanager
import json
from pathlib import Path
import shutil
import sys
import tempfile

from PIL import Image

from generated_paths import ROOT

sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project

# Only test data. Do not add another factory package or alter the active provider.
PROBE = dict(background="f7be", surface="e77d", pressed="be9a",
             text="10a3", accent="01ec", muted="41e9", appearance="light")


def rgb(value):
    # Match the native harness's 565 -> PPM conversion, including truncation.
    n = int(value, 16)
    return (n >> 11) * 255 // 31, ((n >> 5) & 63) * 255 // 63, (n & 31) * 255 // 31


def luminance(color):
    def linear(channel):
        c = channel / 255
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4

    r, g, b = map(linear, color)
    return 0.2126 * r + 0.7152 * g + 0.0722 * b


@contextmanager
def alternate(factory, output):
    with tempfile.TemporaryDirectory(dir=ROOT / "temp") as directory:
        work = Path(directory)
        copy = work / "factory"
        shutil.copytree(factory, copy)
        theme = json.loads((ROOT / "system/theme.json").read_text(encoding="utf-8"))
        theme["components"][0]["values"].update(PROBE)
        (copy / "theme.ignit").write_bytes(compile_project(theme, work))
        frames = Path(output) / "probe"
        frames.mkdir(exist_ok=True)
        (work / "store").mkdir()
        yield work / "store", copy, frames


def check_ink(output, frame, rect, foreground, background):
    """Require actual opaque glyph cores and their supporting fill in both renders."""
    stock = json.loads((ROOT / "system/theme.json").read_text(encoding="utf-8"))
    for folder, palette in ((Path(output), stock["components"][0]["values"]),
                            (Path(output) / "probe", PROBE)):
        path = folder / (frame + ".ppm")
        fg, bg = rgb(palette[foreground]), rgb(palette[background])
        with Image.open(path) as image:
            assert image.getpixel((0, 0)) == rgb(palette["background"]), path
            colors = {color: count for count, color in image.crop(rect).getcolors(280 * 240)}
            assert colors.get(fg, 0) >= 3 and colors.get(bg, 0) >= 3, (path, rect, fg, bg)
        low, high = sorted((luminance(fg), luminance(bg)))
        ratio = (high + 0.05) / (low + 0.05)
        assert ratio >= 4.5, (frame, foreground, background, ratio)
