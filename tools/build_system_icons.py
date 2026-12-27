"""Generate the factory icons and their explicit thematic masks."""
import argparse
import io
import sys
sys.dont_write_bytecode = True
from generation import write_if_changed
import math
from pathlib import Path
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
SCALE = 4
WHITE = (250, 252, 255, 255)


def box(values):
    return tuple(round(value * SCALE) for value in values)


def clock(image, color):
    draw = ImageDraw.Draw(image)
    draw.ellipse(box((9, 9, 39, 39)), outline=color, width=3 * SCALE)
    stroke(draw, [(24, 15), (24, 24), (31, 28)], color)


def stroke(draw, points, color):
    draw.line([box(p) for p in points], fill=color, width=3 * SCALE)
    for x, y in points:
        draw.ellipse(box((x-1.5, y-1.5, x+1.5, y+1.5)), fill=color)


def gear(image, color):
    draw = ImageDraw.Draw(image)
    points = []
    for tooth in range(8):
        for offset, radius in ((-13, 12.5), (-8, 16), (8, 16), (13, 12.5), (22.5, 12.5)):
            angle = math.radians(45 * tooth + offset)
            points.append((24 + radius * math.cos(angle), 24 + radius * math.sin(angle)))
    stroke(draw, points + points[:1], color)
    draw.ellipse(box((17, 17, 31, 31)), outline=color, width=3 * SCALE)


def layers(image, color):
    draw = ImageDraw.Draw(image)
    for y in (17, 24, 31):
        points = [(9, y), (24, y+8), (39, y)]
        if y == 17:
            points.extend([(24, 9), (9, y)])
        stroke(draw, points, color)


def write(directory, name, image):
    path = directory / name
    stream = io.BytesIO()
    image.resize((48, 48), Image.Resampling.LANCZOS).save(stream, format="PNG", optimize=True)
    write_if_changed(path, stream.getvalue())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT / "build/generated/system-icons")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    for name, background in (('clock', (27, 129, 218, 255)), ('settings', (109, 96, 183, 255)),
                             ('services', (24, 142, 184, 255))):
        image = Image.new('RGBA', (48*SCALE, 48*SCALE))
        ImageDraw.Draw(image).rounded_rectangle(box((1, 1, 47, 47)), radius=13*SCALE, fill=background)
        mask = Image.new('RGBA', image.size)
        symbol = {'clock': clock, 'settings': gear, 'services': layers}[name]
        symbol(image, WHITE)
        symbol(mask, WHITE)
        write(args.output, name + '.png', image)
        write(args.output, name + '-mask.png', mask)


if __name__ == '__main__':
    main()
