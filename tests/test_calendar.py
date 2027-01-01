"""Verify local dates, exact month grids, and touch input on an installed calendar."""
import calendar
import json
import subprocess
import sys
import tempfile
from datetime import date, datetime, timezone
from pathlib import Path

from PIL import Image, ImageChops, ImageFont

from generated_paths import EXAMPLES_DIR, FACTORY_DIR, ROOT
from spark_colors import alternate, check_ink

sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project

DRIVER, CHECK, PREVIEWS = map(Path, sys.argv[1:])
SOURCE = ROOT / "examples/calendar"
PACKAGE = EXAMPLES_DIR / "calendar/sample.ignit"
project = json.loads((SOURCE / "project.json").read_text(encoding="utf-8"))
assert PACKAGE.read_bytes() == compile_project(project, SOURCE)
report = json.loads(subprocess.check_output([CHECK, PACKAGE], timeout=10))
assert report["id"] == "flint.calendar" and report["runtime_compatible"]
assert report["declared_budget"] == {"internal_bytes": 49152, "external_bytes": 0, "instructions": 4096}
assert report["required_capabilities"] == 6339
assert {(p["id"], p["scope"]) for p in report["permissions"]} == {
    (name, "") for name in ("ui.render", "ui.resources", "input.focused", "time.read",
                             "time.timer.create", "system.settings.read", "system.locale.read")}

# Cell padding must match the exact advances the compiler writes to the font atlas.
digits = project["resources"][0]
font = ImageFont.truetype(str(SOURCE / digits["path"]), digits["size"])
for ch in "0123456789\u2007":
    assert round(font.getlength(ch)) == 12
assert round(font.getlength("\u2009")) == 3

commands = []
expected = []
monday = calendar.Calendar(firstweekday=calendar.MONDAY)
english = "January February March April May June July August September October November December".split()
russian = "Январь Февраль Март Апрель Май Июнь Июль Август Сентябрь Октябрь Ноябрь Декабрь".split()


def input_event(kind, x=0, y=0, pointer=0, value=0):
    commands.append(f"{kind} {value} {x} {y} {pointer}")
    if kind in ("touch_up", "rotate", "press"):
        commands.append("advance 1")


def tap(x, y=30):
    input_event("touch_down", x, y)
    input_event("touch_up", x, y)


def rotate(delta):
    input_event("rotate", value=delta)


def clock(y, m, d, h=12, minute=0, second=0):
    epoch = int(datetime(y, m, d, h, minute, second, tzinfo=timezone.utc).timestamp())
    commands.append(f"time {epoch}")


def view(today=None, browse=None, ru=False, frame=None):
    commands.append("view")
    expected.append((today, browse, ru))
    if frame is not None:
        commands.append(f"frame {frame}")


def check(line, today, browse, ru):
    fields = line.split("|")
    mark = tuple(map(int, fields[-2:]))
    if not today:
        assert fields[:-2] == (["Время не задано", "Сверьте время в Flare"] if ru
                              else ["Time not set", "Sync time in Flare"]), fields
        assert mark == (-1, -1)
        return
    y, m = browse or today[:2]
    _, month, day = today
    title = (russian if ru else english)[m-1] + f" {y}"
    assert fields[0] == title, (fields[0], title)
    assert fields[1] == (f"Сегодня · {day:02}.{month:02}" if ru else f"Today · {month:02}/{day:02}")
    assert fields[2:9] == ("Пн Вт Ср Чт Пт Сб Вс" if ru else "Mo Tu We Th Fr Sa Su").split()
    weeks = monday.monthdayscalendar(y, m)
    assert len(fields[9:-2]) == 6
    for i, row in enumerate(fields[9:-2]):
        # Each cell uses a pair of digit advances, with one figure space between cells.
        digits = weeks[i].copy() if i < len(weeks) else []
        while digits and not digits[-1]:
            digits.pop()
        cells = ["\u2007\u2007" if not d else str(d).center(5, "\u2009") if d < 10 else str(d)
                 for d in digits]
        assert row == "\u2007".join(cells), (title, i, row, digits)
    if (y, m) == today[:2]:
        row, col = next((i, week.index(day)) for i, week in enumerate(weeks) if day in week)
        # Measured centres of the 4-, 5- and 6-week layouts.
        ys = {4: [103, 137, 171, 205], 5: [96, 125, 154, 183, 212],
              6: [92, 117, 142, 167, 192, 217]}
        assert mark == (32 + col * 36, ys[len(weeks)][row]), (today, mark)
    else:
        assert mark == (-1, -1), (title, mark)


view(frame=0)
tap(247)
rotate(1)
view()
commands.extend(["locale ru", "advance 5000"])
view(ru=True, frame=1)
commands.append("offset 0")
clock(2024, 2, 29)
commands.append("advance 5000")
leap = (2024, 2, 29)
view(leap, ru=True, frame=2)
input_event("touch_down", 247, 30)
commands.append("frame 3")
input_event("touch_up", 247, 30)
view(leap, (2024, 3), True, 4)
tap(33)
view(leap, ru=True)
tap(33)
tap(33)
view(leap, (2023, 12), True)
tap(222, 55)
view(leap, (2024, 1), True)
tap(58, 55)
view(leap, ru=True)
clock(2024, 9, 1)
input_event("press")
view((2024, 9, 1), ru=True, frame=11)
clock(2024, 2, 29)
commands.extend(["locale en", "restart"])
view(leap, frame=5)
commands.extend(["burst", "advance 1"])
view(leap, (2025, 6))
input_event("press")
view(leap)
for x, y in [(-1, 30), (280, 30), (33, -1), (247, 56), (240, 170)]:
    tap(x, y)
# A drag inside one hit target, or a second finger, cannot select a different month.
input_event("touch_down", 33, 30)
input_event("touch_up", 45, 30)
input_event("touch_down", 140, 105)
input_event("touch_down", 247, 30, 1)
input_event("touch_up", 247, 30, 1)
input_event("touch_up", 140, 105)
view(leap)
input_event("touch_down", 33, 30)
input_event("touch_cancel", 33, 30)
input_event("touch_down", 247, 30)
input_event("touch_move", 140, 30)
input_event("touch_up", 247, 30)
input_event("touch_down", 33, 30)
input_event("touch_up", 247, 30)
input_event("touch_down", 33, 30, 1)
input_event("touch_up", 33, 30, 2)
input_event("touch_cancel", 33, 30, 1)
for event in ["focus_lost 0 0 0 0\nfocus_gained 0 0 0 0", "pause"]:
    input_event("touch_down", 247, 30)
    commands.append(event)
    input_event("touch_up", 247, 30)
view(leap)

# Immediately before and after local midnight, then across a year boundary.
commands.append("offset 345")
clock(2024, 2, 29, 18, 14, 59)
commands.extend(["restart", "advance 999"])
view(leap)
commands.append("advance 1")
view((2024, 3, 1))
commands.append("offset 840")
clock(2024, 12, 31, 9, 59, 59)
commands.append("restart")
view((2024, 12, 31))
commands.append("advance 1000")
view((2025, 1, 1), frame=6)
commands.extend(["offset -720", "advance 60000"])
view((2024, 12, 30))
commands.append("offset 0")
clock(2025, 8, 31, 23, 59, 59)
input_event("press")
view((2025, 8, 31), frame=7)
tap(33)
commands.append("advance 1000")
view((2025, 9, 1), (2025, 7))
tap(140)
view((2025, 9, 1))
clock(2025, 11, 30)
commands.append("pause")
view((2025, 11, 30), frame=8)
clock(2027, 2, 28)
commands.append("restart")
view((2027, 2, 28), frame=9)

# Core accepts these two UTC endpoints. Browsing is independent of time_set limits.
commands.extend(["time 1700000000", "restart"])
view((2023, 11, 14))
commands.extend(["time 4102444800", "restart"])
today = (2100, 1, 1)
view(today)
tap(247)
view(today, (2100, 2), frame=10)
rotate(-2147483648)
tap(57, 10)
view(today, (1, 1), frame=12)
rotate(2147483647)
tap(247)
view(today, (9999, 12), frame=13)
input_event("press")
view(today)
rotate((1900 - 2100) * 12)
view(today, (1900, 1))

# Repeat the captured UI cases under a test provider, without repeating the date sweep.
captured = commands.copy()

# One whole Gregorian cycle, including 1900, 2000, 2100 and 2200.
for year in range(1900, 2300):
    for month in range(1, 13):
        if (year, month) != (1900, 1):
            rotate(1)
        view(today, (year, month))

# Let the simulated monotonic clock run forward from the last accepted UTC instant.
# Exercise day decoding as well as month browsing, including the offset at year 10000.
input_event("press")
previous = date(*today)
for target in [date(2100, 2, 28), date(2100, 3, 1), date(2200, 3, 1),
               date(2300, 3, 1), date(2400, 2, 29), date(2400, 3, 1),
               date(9999, 12, 31)]:
    commands.append(f"advance {(target - previous).days * 86400000}")
    view((target.year, target.month, target.day))
    previous = target
commands.extend(["offset 840", "advance 36000000"])
view()
commands.extend(["offset 0", "advance 5000"])
view((9999, 12, 31))

PREVIEWS.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(dir=ROOT / "temp") as store:
    result = subprocess.run([DRIVER, store, FACTORY_DIR, PACKAGE, PREVIEWS],
                            input="\n".join(commands) + "\n", stdout=subprocess.PIPE,
                            encoding="utf-8", timeout=80, check=True)
lines = result.stdout.splitlines()
assert len(lines) == len(expected), len(lines)
for line, case in zip(lines, expected):
    check(line, *case)

for index, name in ((0, "en-unset"), (1, "ru-unset"), (2, "ru"), (7, "en")):
    with Image.open(PREVIEWS / f"{index}.ppm") as actual, Image.open(SOURCE / f"{name}.png") as guide:
        assert not ImageChops.difference(actual, guide).getbbox(), name

# A pressed arrow repaints inside the matching target.
with Image.open(PREVIEWS / "2.ppm") as idle, Image.open(PREVIEWS / "3.ppm") as down:
    assert ImageChops.difference(idle, down).getbbox() == (228, 10, 266, 48)
print(f"Calendar: {len(lines)} views including 4800 consecutive months verified")

with alternate(FACTORY_DIR, PREVIEWS) as (store, factory, output):
    subprocess.run([DRIVER, store, factory, PACKAGE, output], input="\n".join(captured) + "\n",
                   stdout=subprocess.PIPE, encoding="utf-8", timeout=20, check=True)
# February 29, Saturday/Sunday, arrow held, first/last supported month.
check_ink(PREVIEWS, "2", (128, 201, 152, 223), "text", "background")
check_ink(PREVIEWS, "2", (124, 200, 156, 224), "accent", "background")
check_ink(PREVIEWS, "2", (198, 75, 262, 196), "text", "surface")
check_ink(PREVIEWS, "3", (228, 10, 266, 48), "accent", "pressed")
check_ink(PREVIEWS, "12", (14, 10, 52, 48), "muted", "surface")
check_ink(PREVIEWS, "13", (228, 10, 266, 48), "muted", "surface")
