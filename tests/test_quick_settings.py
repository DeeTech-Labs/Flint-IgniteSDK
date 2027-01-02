"""Run the native quick panel against the active build's generated factory."""
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageChops

from generated_paths import FACTORY_DIR, ROOT
from spark_colors import alternate, check_ink

sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project

# Count complete contacts to detect a missing replay or a leaked system gesture.
FACE = """
local down, up = 0, 0
return {
    update = function() ignite.value('counts', down..'/'..up) end,
    event = function(kind)
        if kind == 'touch_down' then down = down + 1 end
        if kind == 'touch_up' then up = up + 1 end
        ignite.value('counts', down..'/'..up)
    end
}
"""
project = {
    "id": "test.face", "name": "Touch", "publisher": "tests", "version": 1,
    "components": [{
        "id": "main", "type": "watchface", "app_api": 1, "capabilities": 6337,
        "ui": [{"kind": "rect", "w": 280, "h": 240},
               {"kind": "text", "text": "${app.counts}"}],
        "logic": {"language": "lua", "path": "face.lua"},
        "budget": {"internal": 49152, "external": 0, "instructions": 4096},
        "permissions": ["ui.render", "input.focused"],
    }],
}

output = Path(sys.argv[2])
output.mkdir(parents=True, exist_ok=True)
(ROOT / "temp").mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=ROOT / "temp") as store, \
        tempfile.TemporaryDirectory(dir=ROOT / "temp") as scratch:
    root = Path(scratch)
    factory = root / "factory"
    shutil.copytree(FACTORY_DIR, factory)
    (root / "face.lua").write_text(FACE, encoding="utf-8")
    (factory / "face.ignit").write_bytes(compile_project(project, root))
    mute = {
        "id": "test.mute", "name": "Mute", "publisher": "tests", "version": 1,
        "components": [{
            "id": "main", "type": "watchface", "capabilities": 1,
            "ui": [{"kind": "rect", "w": 280, "h": 240},
                   {"kind": "text", "text": "${settings:audio_muted}"}],
            "budget": {"internal": 16384, "external": 0, "instructions": 4096},
            "permissions": ["ui.render", "system.settings.read"],
        }],
    }
    (factory / "mute.ignit").write_bytes(compile_project(mute, root))
    subprocess.run([sys.argv[1], store, factory, output], check=True, timeout=25)

    with alternate(factory, output) as (other, copy, frames):
        subprocess.run([sys.argv[1], other, copy, frames], check=True, timeout=25)

screens = {"en": "en", "ru": "ru", "automatic": "automatic"} if sys.argv[3] == "1" else {"manual": "no-lua"}
if sys.argv[3] == "1":
    screens.update({"ru-watch-only": "watch-only-ru", "economy": "economy-en"})
screens.update({name: name for name in ("tools-en", "tools-ru", "lock-en", "lock-ru",
                                          "flash-en", "flash-ru")})
for name, asset in screens.items():
    documented = ROOT / ".github" / "assets" / f"quick-{asset}.png"
    with Image.open(output / f"{name}.ppm") as actual, Image.open(documented) as expected:
        if actual.size != expected.size or actual.tobytes() != expected.convert("RGB").tobytes():
            raise AssertionError(f"Quick settings frame differs from {documented}")

for idle, down in (("en", "sound-pressed"), ("ru", "silent-pressed")):
    with Image.open(output / f"{idle}.ppm") as before, Image.open(output / f"{down}.ppm") as pressed:
        assert ImageChops.difference(before, pressed).getbbox() == (12, 172, 136, 226)
    check_ink(output, idle, (14, 10, 52, 48), "accent", "surface")
    check_ink(output, down, (12, 172, 136, 226), "text", "pressed")
check_ink(output, "en", (12, 56, 268, 100), "background", "accent")
check_ink(output, "economy-pressed", (12, 56, 268, 100), "text", "pressed")
check_ink(output, "ru-watch-only", (144, 172, 268, 226), "muted", "surface")
check_ink(output, "limited", (12, 172, 136, 226), "muted", "surface")

for folder in (output, output / "probe"):
    with Image.open(folder / "white.ppm") as white:
        assert white.getcolors() == [(280 * 240, (255, 255, 255))]
    for name, y in (("flash-en", 198), ("flash-ru", 46), ("flash-max", 46)):
        with Image.open(folder / f"{name}.ppm") as image:
            assert image.getpixel((15, y)) == (0, 0, 0)
            assert image.getpixel((15, 244 - y)) == (255, 255, 255)
            assert sum(n for n, rgb in image.getcolors(65536) if rgb == (255, 255, 255)) > 280 * 240 * 0.95
            with Image.open(output / f"{name}.ppm") as reference:
                assert image.tobytes() == reference.tobytes()
    with Image.open(folder / "flash-error.ppm") as error:
        assert error.crop((0, 0, 280, 80)).getcolors() == [(280 * 80, (255, 255, 255))]
for language in ("ru", "en"):
    for state in ("Starting", "Advertising", "Connected", "Stopping", "Error", "Unavailable", "Off"):
        frame = f"ble-{language}-{state}"
        check_ink(output, frame, (155, 17, 267, 38), "muted", "background")
        for folder in (output, output / "probe"):
            with Image.open(folder / f"{frame}.ppm") as image:
                # Include antialiasing when measuring the gap between Bluetooth and its value.
                background = image.getpixel((0, 0))
                columns = [x for x in range(58, 268)
                           if any(image.getpixel((x, y)) != background for y in range(17, 38))]
                title_end = max(x for x in columns if x < 155)
                status_start = min(x for x in columns if x >= 155)
                assert status_start - title_end - 1 >= 8, (frame, title_end, status_start)
    check_ink(output, "tools-" + language, (155, 17, 267, 38), "muted", "background")
    check_ink(output, "tools-" + language, (12, 56, 136, 216), "text", "surface")
    check_ink(output, "tools-" + language, (144, 56, 268, 216), "text", "surface")
    check_ink(output, "lock-" + language, (24, 148, 256, 216), "text", "surface")
check_ink(output, "light-pressed", (12, 56, 136, 216), "text", "pressed")
check_ink(output, "lock-pressed", (144, 56, 268, 216), "text", "pressed")
check_ink(output, "holding", (24, 148, 256, 216), "text", "pressed")
check_ink(output, "release", (24, 148, 256, 216), "background", "accent")

if sys.argv[3] == "1":
    for language in ("ru", "en"):
        prefix = f"brightness-{language}-"
        for asset, state in (("brightness", "limit"), ("brightness-fallback", "reserve-limited")):
            with Image.open(ROOT / "docs" / language / (asset + ".png")) as expected, \
                    Image.open(output / (prefix + state + ".ppm")) as actual:
                assert actual.size == expected.size == (280, 240)
                assert actual.tobytes() == expected.convert("RGB").tobytes()
        for folder in (output, output / "probe"):
            for before, after in (("limit", "pressed"), ("automatic", "reserve-pressed")):
                with Image.open(folder / (prefix + before + ".ppm")) as idle, \
                        Image.open(folder / (prefix + after + ".ppm")) as pressed:
                    assert ImageChops.difference(idle, pressed).getbbox() == (201, 172, 261, 220)
        check_ink(output, prefix + "limit", (24, 13, 256, 34), "text", "background")
        for hint in ("limit", "waiting", "fallback"):
            check_ink(output, prefix + hint, (24, 37, 256, 58), "muted", "background")
        check_ink(output, prefix + "limit", (84, 184, 196, 205), "accent", "surface")
        check_ink(output, prefix + "pressed", (201, 172, 261, 220), "accent", "pressed")
        check_ink(output, prefix + "automatic", (24, 142, 256, 163), "text", "surface")
        check_ink(output, prefix + "automatic", (19, 172, 79, 220), "accent", "background")
        check_ink(output, prefix + "reserve-min", (19, 172, 79, 220), "muted", "background")
        check_ink(output, prefix + "reserve-max", (201, 172, 261, 220), "muted", "background")
        check_ink(output, prefix + "reserve-pressed", (201, 172, 261, 220), "accent", "pressed")
        check_ink(output, prefix + "reserve-limited", (84, 184, 196, 205), "accent", "surface")
        check_ink(output, prefix + "no-als", (28, 85, 190, 106), "muted", "surface")
