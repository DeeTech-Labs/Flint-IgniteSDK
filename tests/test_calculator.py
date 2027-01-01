"""Run the generated calculator on the real host Core, with Spark touch coordinates."""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageChops

from generated_paths import EXAMPLES_DIR, FACTORY_DIR, ROOT
from spark_colors import alternate, check_ink

sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project, scene

DRIVER, CHECK, PREVIEWS = map(Path, sys.argv[1:])
SOURCE = ROOT / "examples/calculator"
PACKAGE = EXAMPLES_DIR / "calculator/sample.ignit"
project = json.loads((SOURCE / "project.json").read_text(encoding="utf-8"))
assert PACKAGE.read_bytes() == compile_project(project, SOURCE)
report = json.loads(subprocess.check_output([CHECK, PACKAGE], timeout=10))
assert report["id"] == "flint.calculator" and report["runtime_compatible"]
assert report["declared_budget"] == dict(internal_bytes=49152, external_bytes=0, instructions=4096)

nodes = project["components"][0]["ui"]
wire = scene(nodes)
print(f"Scene: {len(nodes)} ops, {int.from_bytes(wire[8:10], 'big')} data bytes")
rows = ["789C⌫", "456×÷", "123+−", "±0.="]
centers = {key: (218 if key == "=" else 36 + 52 * x, 70 + 45 * y)
           for y, row in enumerate(rows) for x, key in enumerate(row)}
labels = [node for node in nodes if node["kind"] in ("text", "bitmap") and node["y"] >= 48]
assert len(labels) == len(centers)
for label, (key, (x, y)) in zip(labels, centers.items()):
    if key in (".", "⌫"):
        assert label["kind"] == "bitmap" and (label["x"] + 8, label["y"] + 8) == (x, y)
    else:
        assert label["text"] == key and label["center"] and label["x"] == x
        assert 7 <= label["y"] - y <= 11

commands = []
expected = []


def contact(kind, key, pointer=0):
    x, y = centers[key] if isinstance(key, str) else key
    commands.append(f"touch_{kind} {x} {y} {pointer}")


def tap(key):
    contact("down", key)
    contact("up", key)


def check(keys, result):
    for key in keys:
        tap(key)
    commands.append("display")
    expected.append((keys, result))


check("", "0")
commands.append("frame 0")
for i, key in enumerate(centers, 1):
    contact("down", key)
    commands.append(f"frame {i}")
    contact("cancel", key)
check("", "0")

# A release, a drag, a foreign pointer or a lifecycle change cannot complete a tap.
contact("up", "8")
contact("down", "8")
contact("up", "9")
contact("down", "7")
contact("move", "4")
contact("up", "7")
contact("down", "8", 1)
contact("up", "8", 2)
contact("cancel", "8", 1)
contact("down", "1")
commands.extend(["focus_lost 0 0 0", "focus_gained 0 0 0"])
contact("up", "1")
contact("down", "2")
commands.append("pause")
contact("up", "2")
for point in [(9, 70), (270, 70), (36, 47), (88, 228), (-1, 100), (280, 240)]:
    tap(point)
check("", "0")
tap((61, 70))
tap((62, 70))
tap((140, 212))  # Buffered down/up in the system gesture band.
check("", "78.")
check("5+", "78.5")
tap((88, 227))
check("1", "1")
tap((267, 219))
check("", "79.5")

for keys, result in [
    ("C00012..030", "12.030"), ("⌫", "12.03"), ("⌫⌫", "12."), ("⌫⌫", "1"),
    ("⌫⌫", "0"), (".1+.2=", "0.3"), ("=.75", "0.75"),
    ("C±.5×±.2=", "0.1"), ("±", "−0.1"), ("+1=", "0.9"),
    ("C10−12=", "−2"), ("×3=", "−6"), ("±÷4=", "1.5"),
    ("C2+3×4=", "20"), ("C3+×2=", "6"), ("C8+⌫2", "82"),
    ("C±0=", "0"), ("±3", "−3"), ("C7−±2=", "9"), ("C7÷3=", "2.33333"),
    ("C2÷3=", "0.66667"), ("C±1÷200000=", "−0.00001"),
    ("C.00001×.5=", "0.00001"), ("C.00001×.49=", "0"),
    ("C999999999.999999", "99999999.99999"), ("±", "−99999999.99999")
]:
    check(keys, result)
commands.append("frame 20")
check("×1=", "−99999999.99999")
check("−.00001=", "Overflow")
check("1÷0=", "Division by zero")
commands.append("frame 21")
check("+=", "Division by zero")
check("⌫", "0")
check("99999999.99999×99999999.99999=", "Overflow")
check("C99999999.99999÷.00001=", "Overflow")
check("C99999999.99999+0.00001=", "Overflow")
check(".1÷.00001=", "10000")
check("C12.5×", "12.5")
contact("down", "4")
commands.append("frame 22")
contact("up", "4")
check("=", "50")
commands.append("russian")
check("C1÷±0=", "Деление на ноль")
commands.append("frame 23")
check("C99999999+1=", "Переполнение")

PREVIEWS.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(dir=ROOT / "temp") as store:
    result = subprocess.run([DRIVER, store, FACTORY_DIR, PACKAGE, PREVIEWS],
                            input="\n".join(commands) + "\n", stdout=subprocess.PIPE,
                            encoding="utf-8", timeout=20, check=True)
actual = result.stdout.splitlines()
assert len(actual) == len(expected), actual
for i, ((keys, wanted), got) in enumerate(zip(expected, actual)):
    assert wanted == got, (i, keys, wanted, got)

with Image.open(PREVIEWS / "22.ppm") as actual, Image.open(SOURCE / "preview.png") as guide:
    assert not ImageChops.difference(actual, guide).getbbox()

# Press feedback must stay inside the intended cell, including both halves of equals.
with Image.open(PREVIEWS / "0.ppm") as idle:
    assert idle.size == (280, 240)
    for i, (key, (x, y)) in enumerate(centers.items(), 1):
        with Image.open(PREVIEWS / f"{i}.ppm") as down:
            bounds = ImageChops.difference(idle, down).getbbox()
            half = 50 if key == "=" else 24
            assert bounds == (x - half, y - 20, x + half, y + 21), (key, bounds)
print(f"Calculator: {len(expected)} display checks and {len(centers)} touch targets passed")

with alternate(FACTORY_DIR, PREVIEWS) as (store, factory, output):
    subprocess.run([DRIVER, store, factory, PACKAGE, output], input="\n".join(commands) + "\n",
                   stdout=subprocess.PIPE, encoding="utf-8", timeout=20, check=True)
for frame in ("21", "23"):
    check_ink(PREVIEWS, frame, (8, 4, 272, 42), "accent", "background")
check_ink(PREVIEWS, "0", (168, 50, 216, 91), "accent", "surface")
check_ink(PREVIEWS, "4", (168, 50, 216, 91), "accent", "pressed")
check_ink(PREVIEWS, "19", (168, 185, 268, 226), "text", "pressed")
check_ink(PREVIEWS, "22", (176, 129, 208, 133), "accent", "surface")
