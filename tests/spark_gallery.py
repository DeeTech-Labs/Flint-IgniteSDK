"""Assemble a native-resolution Spark contact sheet from the SDK test frames."""
import argparse
from pathlib import Path

from PIL import Image

# Keep each row together. Only the sheet gets a mask. Do not change the source PPMs.
ROWS = (
    ("system-ui/ru-clock-synced", "chooser/collection/stock-ru", "quick/ru", "system-ui/themed/catalog/ru-sections"),
    ("system-ui/ru-settings", "services/list-ru", "services/detail-ru", "system-ui/states/ru-pairing"),
    ("alarm/ru-full", "alarm/ru-edit", "alarm/ru-ring", "system-ui/states/ru-removing"),
    ("system-calendar/ru-marked", "system-calendar/ru-agenda",
     "system-calendar/ru-edit", "system-calendar/ru-keys"),
    ("calendar/2", "calculator/22", "timer/ru-seconds", "stopwatch/ru/paused"),
    ("calendar/13", "calculator/20", "timer/en-maximum", "stopwatch/en/limit"),
    ("touch/apps-drag", "touch/settings-timeout-pressed", "quick/limited", "alarm/en-back-pressed"),
    ("watchface/ember/before", "watchface/mono/before", "watchface/terminal/before",
     "watchface/essential/before"),
    ("watchface/midnight/before", "watchface/dusk/before", "watchface/pulse/before",
     "watchface/dashboard/before"),
)


def controls(lang):
    date, error = ("2", "23") if lang == "ru" else ("7", "21")
    for row in ((f"calendar/{date}", "calculator/22", f"timer/{lang}-maximum",
                 f"stopwatch/{lang}/failed"),
                (f"quick/{lang}", f"alarm/{lang}-back-pressed",
                 f"system-ui/{lang}-settings-west", f"calculator/{error}")):
        yield row
        yield tuple(path.replace("/", "/probe/", 1) for path in row)


def gallery(build, rows, output):
    width, height, radius, gap = 280, 240, 43, 16
    size = (width, height)
    # The preview uses pixel centers. The clearance test uses the outermost pixel edges.
    mask = Image.new("L", size, 255)
    for y in range(radius):
        for x in range(radius):
            if (radius - x - 0.5)**2 + (radius - y - 0.5)**2 > radius**2:
                for px in (x, width - 1 - x):
                    for py in (y, height - 1 - y):
                        mask.putpixel((px, py), 0)
    columns = len(rows[0])
    sheet = Image.new("RGBA", ((width + gap) * columns + gap, (height + gap) * len(rows) + gap))
    for row, names in enumerate(rows):
        for col, name in enumerate(names):
            group, frame = name.split("/", 1)
            source = build / f"{group}-previews" / f"{frame}.ppm"
            with Image.open(source) as image:
                if image.mode != "RGB" or image.size != size:
                    raise ValueError(f"Expected a 280x240 RGB frame in {source}")
                sheet.paste(image, (gap + col * (width + gap), gap + row * (height + gap)), mask)
    output = build / output
    sheet.save(output, dpi=(width * 25.4 / 32.63, height * 25.4 / 27.97))
    print(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="SDK build directory after running the UI tests")
    build = parser.parse_args().build
    gallery(build, ROWS, "spark-ui.png")
    for language in ("ru", "en"):
        gallery(build, list(controls(language)), f"controls-{language}.png")
        icons = [[f"system-ui/{mode}/catalog/{language}-{group}"
                  for group in ("sections", "sections-last", "apps")]
                 for mode in ("themed", "normal")]
        gallery(build, icons, f"icons-{language}.png")
