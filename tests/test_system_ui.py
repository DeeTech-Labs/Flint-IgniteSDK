import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageChops

from generated_paths import EXAMPLES_DIR, FACTORY_DIR, ROOT

sys.path.insert(0, str(ROOT / 'tools'))
from compile_ignite import compile_project
from spark_colors import alternate, check_ink, rgb
from flim import encode

with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    factory = root / 'factory'
    factory.mkdir()
    for source in (ROOT / 'system').glob('*.json'):
        # This fixture exercises exactly two factory rows before adding user apps.
        if source.stem in ('alarms', 'watchfaces', 'timer', 'calendar'):
            continue
        (factory / (source.stem + '.ignit')).write_bytes(compile_project(
            json.loads(source.read_text(encoding='utf-8')), source.parent))
    # Two example apps, a standalone watchface and a mixed package exercise the catalog.
    # The short titles and bundled icons are test fixtures only.
    for example, title, icon in (
            ('pc-monitor', 'Монитор', ROOT / 'examples/icons/main.png'),
            ('counter', 'Счётчик', ROOT / 'system/assets/services.png')):
        fixture = root / example
        shutil.copytree(ROOT / 'examples' / example, fixture)
        shutil.copyfile(icon, fixture / 'menu.png')
        project = json.loads((fixture / 'project.json').read_text(encoding='utf-8'))
        project['name'] = title
        project['icons'] = {'main': 100}
        project['resources'] = [{'id': 100, 'path': 'menu.png', 'format': 'image',
                                 'representation': 'INDEX8'}]
        project['components'][0]['capabilities'] |= 2
        (root / f'{example}.ignit').write_bytes(compile_project(project, fixture))
    face = {
        'id': 'main', 'type': 'watchface', 'role': 'clock', 'capabilities': 1,
        'permissions': ['ui.render', 'time.read'],
        'budget': {'internal': 16384, 'external': 0, 'instructions': 4096},
        'ui': [{'kind': 'rect', 'w': 280, 'h': 240, 'color': '#102030'},
               {'kind': 'text', 'x': 60, 'y': 120, 'text': '${time.read}', 'color': '#ffffff'}],
    }
    tool = {
        'id': 'tool', 'type': 'app', 'capabilities': 1, 'permissions': ['ui.render'],
        'budget': {'internal': 16384, 'external': 0, 'instructions': 4096},
        'ui': [{'kind': 'rect', 'w': 280, 'h': 240, 'color': '#102030'}],
    }
    # The first component is intentionally not the launch target of the mixed package.
    for package, title, components in (
            ('watchface', 'Dial', [face]), ('mixed', 'Tools', [face, tool])):
        project = {'id': 'test.' + package, 'name': title, 'publisher': 'tests',
                   'version': 1, 'components': components}
        (root / f'{package}.ignit').write_bytes(compile_project(project, root))
    subprocess.run([sys.argv[1], str(root / 'store'), str(factory), sys.argv[2],
                    str(root)], check=True)

    with alternate(factory, sys.argv[2]) as (store, copy, frames):
        subprocess.run([sys.argv[1], store, copy, frames, root], check=True)

    payload = {
        'id': 'test.ui-payload',
        'name': 'Test application',
        'publisher': 'tests',
        'version': 1,
        'components': [
            {
                'id': 'main',
                'type': 'app',
                'ui': [
                    {
                        'kind': 'rect',
                        'w': 280,
                        'h': 240,
                        'color': '#000000'
                    }
                ],
                'permissions': [
                    {
                        'id': 'companion.pc.metrics',
                        'scope': 'cpu,ram'
                    },
                    'ui.render'
                ],
                'budget': {
                    'internal': 24576,
                    'external': 0,
                    'instructions': 4096
                },
                'capabilities': 1
            }
        ]
    }
    (root / 'payload.ignit').write_bytes(compile_project(payload, root))
    fault = json.loads((ROOT / 'examples/counter/project.json').read_text(encoding='utf-8'))
    fault['id'] = 'test.ui-fault'
    fault["components"][0]["permissions"] = ['ui.render']
    (root / 'main.lua').write_text('return {update=function(dt) if dt>0 then while true do end end end}')
    (root / 'fault.ignit').write_bytes(compile_project(fault, root))
    subprocess.run([sys.argv[3], str(root), str(factory),
                    str(Path(sys.argv[2]) / 'states')], check=True)

    # Exercise maximal UTF-8 names and a catalogue larger than the visible four rows.
    for index, name in enumerate(('Ш' * 48, 'W' * 96, '時計' * 16, '🕐' * 24, 'A')):
        project = {
            'id': f'a.stress-{index}',
            'name': name,
            'publisher': 'tests',
            'version': 1,
            'components': [
                {
                    'id': 'main',
                    'type': 'app',
                    'ui': [
                        {
                            'kind': 'rect',
                            'w': 280,
                            'h': 240,
                            'color': '#000000'
                        }
                    ],
                    'permissions': ['ui.render'],
                    'budget': {
                        'internal': 24576,
                        'external': 0,
                        'instructions': 4096
                    },
                    'capabilities': 1
                }
            ]
        }
        (factory / f'stress-{index}.ignit').write_bytes(compile_project(project, root))
    subprocess.run([sys.argv[1], str(root / 'stress-store'), str(factory),
                    str(Path(sys.argv[2]) / 'stress')], check=True)

    # A stock clock remains available as the home screen even when the menu is empty.
    empty = root / 'empty-factory'
    empty.mkdir()
    for source in (ROOT / 'system').glob('*.json'):
        if source.stem in ('settings', 'services', 'alarms', 'watchfaces', 'timer', 'calendar'):
            continue
        project = json.loads(source.read_text(encoding='utf-8'))
        (empty / (source.stem + '.ignit')).write_bytes(compile_project(project, source.parent))
    subprocess.run([sys.argv[1], str(root / 'empty-store'), str(empty),
                    str(Path(sys.argv[2]) / 'empty')], check=True)
    # An empty manifest name is invalid. Spaces, missing glyphs and literal '?' are valid.
    labels = root / 'label-factory'
    shutil.copytree(empty, labels)
    project = {'id': 'blank', 'name': '', 'publisher': 'tests', 'version': 1,
               'components': [dict(tool, id='c' * 64)]}
    try:
        compile_project(project, root)
    except ValueError as error:
        assert 'invalid name' in str(error)
    else:
        raise AssertionError('empty app name accepted')
    for package, title in (('blank', '   '), ('clock.' + 'x' * 58, '時計🕐 ' * 8),
                           ('mixed', '🕐Часы'), ('literal', '???')):
        project.update(id=package, name=title)
        (labels / f'{package}.ignit').write_bytes(compile_project(project, root))
    subprocess.run([sys.argv[1], str(root / 'label-store'), str(labels),
                    str(Path(sys.argv[2]) / 'labels')], check=True)

    # Keep all 120 app rows independent of the factory app set and hidden watchfaces.
    large = root / 'large-factory'
    shutil.copytree(empty, large)
    for index in range(120):
        project = {'id': f'test.large-{index}', 'name': f'App {index}', 'publisher': 'tests',
                   'version': 1, 'components': [tool]}
        (large / f'large-{index}.ignit').write_bytes(compile_project(project, root))
    subprocess.run([sys.argv[1], str(root / 'large-store'), str(large),
                    str(Path(sys.argv[2]) / 'large')], check=True)
    shutil.copyfile(factory / 'settings.ignit', empty / 'settings.ignit')
    subprocess.run([sys.argv[1], str(root / 'single-store'), str(empty),
                    str(Path(sys.argv[2]) / 'single')], check=True)

# Only Services retains a Back button here. Settings has five full-width rows.
frames = Path(sys.argv[2])
with Image.open(frames / "ru-apps-5.ppm") as idle:
    with Image.open(frames / "ru-apps-5-track-down.ppm") as down:
        assert idle.getpixel((270, 92)) != idle.getpixel((0, 0))
        assert not ImageChops.difference(idle, down).getbbox()
with Image.open(frames / "en-services.ppm") as services:
    back = services.crop((0, 0, 58, 56))
    field = Image.new("RGB", back.size, back.getpixel((0, 0)))
    assert ImageChops.difference(back, field).getbbox() == (14, 10, 52, 48)
    for lang in ("en", "ru"):
        with Image.open(frames / f"{lang}-services.ppm") as frame:
            assert frame.crop((0, 0, 58, 56)).tobytes() == back.tobytes(), lang
        with Image.open(frames / f"{lang}-settings.ppm") as frame:
            for row in range(5):
                y = 10 + row * 45
                card = frame.crop((0, y, 280, y + 40))
                field = Image.new("RGB", card.size, frame.getpixel((0, 0)))
                assert ImageChops.difference(card, field).getbbox() == (14, 0, 266, 40)
                if row == 3:
                    check_ink(frames, f"{lang}-settings", (28, y, 256, y + 40), "muted", "surface")
                else:
                    check_ink(frames, f"{lang}-settings", (30, y, 46, y + 40), "accent", "surface")
        check_ink(frames, f"{lang}-settings-display-limited", (24, 200, 256, 222), "muted", "surface")

for lang in ("en", "ru"):
    with Image.open(frames / f"{lang}-settings-display-limited.ppm") as actual, \
            Image.open(ROOT / "docs" / lang / "display.png") as expected:
        assert actual.tobytes() == expected.convert("RGB").tobytes()
    with Image.open(frames / f"{lang}-power-0.ppm") as balanced:
        with Image.open(frames / f"{lang}-power-down.ppm") as down:
            assert ImageChops.difference(balanced, down).getbbox() == (14, 190, 266, 230)
        with Image.open(frames / f"{lang}-power-reopen.ppm") as reopened:
            assert not ImageChops.difference(balanced, reopened).getbbox()
    with Image.open(frames / f"{lang}-formats-default.ppm") as enabled:
        for zone, x in (("west", 176), ("east", 231)):
            name = f"{lang}-settings-{zone}"
            with Image.open(frames / f"{name}.ppm") as idle:
                assert idle.getpixel((x, 31)) != enabled.getpixel((x, 31)), name
                for phase in ("down", "up"):
                    with Image.open(frames / f"{name}-{phase}.ppm") as contact:
                        assert not ImageChops.difference(idle, contact).getbbox(), (name, phase)
    for folder in (frames, frames / "probe"):
        with Image.open(folder / f"{lang}-formats-default.ppm") as idle, Image.open(folder / f"{lang}-formats-pressed.ppm") as held:
            assert ImageChops.difference(idle, held).getbbox() == (14, 105, 266, 152)
    with Image.open(frames / f"{lang}-formats-us.ppm") as actual, \
            Image.open(ROOT / "docs" / lang / "formats.png") as expected:
        assert actual.size == expected.size == (280, 240)
        assert actual.tobytes() == expected.convert("RGB").tobytes()
    check_ink(frames, f"{lang}-formats-default", (26, 206, 254, 227), "muted", "background")
    for row in range(3):
        y = 55 + row * 50
        check_ink(frames, f"{lang}-formats-default", (24, y, 264, y + 44), "text", "surface")
    check_ink(frames, f"{lang}-formats-pressed", (24, 105, 264, 149), "text", "pressed")
    for row in range(5):
        y = 10 + row * 45
        check_ink(frames, f"{lang}-power-{row}", (24, y, 248, y + 32), "text", "surface")
    check_ink(frames, lang + "-power-down", (24, 190, 248, 230), "text", "pressed")
    check_ink(frames, lang + "-settings", (60, 10, 157, 48), "text", "surface")
    check_ink(frames, lang + "-settings-west", (157, 18, 196, 44), "muted", "background")
    check_ink(frames, lang + "-services", (14, 10, 52, 48), "accent", "surface")


def expected_icon(path, themed, palette):
    # Reproduce FLIM alpha compositing in the 5/6/5 channels before PPM expansion.
    def channels(value):
        n = int(palette[value], 16)
        return n >> 11, (n >> 5) & 63, n & 31

    paper, ink = channels("background"), channels("accent")
    with Image.open(path) as source:
        assert source.size == (48, 48)
        _, image = encode(source, "A4", "alpha") if themed else encode(source, "INDEX8")
    pixels = bytearray()
    for r, g, b, alpha in image.getdata():
        front = ink if themed else (r >> 3, g >> 2, b >> 3)
        for fg, bg, maximum in zip(front, paper, (31, 63, 31)):
            channel = (fg * alpha + bg * (255 - alpha) + 127) // 255
            pixels.append(channel * 255 // maximum)
    return bytes(pixels)


def check_icons(frame, expected, background, labels):
    # Filesystem order varies. Require four distinct full 48x48 icons per viewport.
    pending = expected.copy()
    rows = {}
    with Image.open(frame) as image:
        # All space outside icons, labels, dividers and scrollbar is plain background.
        blank = Image.new("RGB", image.size, background)
        content = image.copy()
        for row in range(4):
            y = 8 + 56 * row
            icon = (24, y + 4, 72, y + 52)
            pixels = image.crop(icon).tobytes()
            assert pixels in pending, (frame, row, list(pending.values()))
            rows[pending.pop(pixels)] = y
            content.paste(background, icon)
            label = (84, y + 12, 248, y + 44)
            assert ImageChops.difference(image.crop(label), blank.crop(label)).getbbox(), (frame, row)
            # The same label can recur in the overlapping view only for the same icon.
            rendered = image.crop(label).tobytes()
            assert labels.setdefault(rendered, pixels) == pixels, (frame, row)
            content.paste(background, label)
            content.paste(background, (84, y + 55, 252, y + 56))
        content.paste(background, (269, 43, 272, 197))
        assert not ImageChops.difference(content, blank).getbbox(), frame
    return rows


# Six factory rows plus four installed apps. Installing all ten faces must
# not add rows. Only the system.watchfaces app uses the stock clock glyph.
with tempfile.TemporaryDirectory(dir=ROOT / "temp") as work:
    directory = Path(work)
    catalog = directory / "factory"
    shutil.copytree(FACTORY_DIR, catalog)
    install = directory / "install"
    install.mkdir()
    apps = ("calendar", "calculator", "timer", "stopwatch")
    faces = sorted(EXAMPLES_DIR.glob("face-*/sample.ignit"))
    assert len(faces) == 10
    for package in faces + [EXAMPLES_DIR / name / "sample.ignit" for name in apps]:
        shutil.copyfile(package, install / (package.parent.name + ".ignit"))
    theme = json.loads((ROOT / "system/theme.json").read_text(encoding="utf-8"))
    palette = theme["components"][0]["values"]
    for mode in ("themed", "normal"):
        palette["icons"] = mode
        (catalog / "theme.ignit").write_bytes(compile_project(theme, directory))
        themed = mode == "themed"
        output = frames / mode / "catalog"
        subprocess.run([sys.argv[1], directory / mode, catalog, output, install], check=True)
        sections = ("clock", "settings", "services", "alarms", "timer", "calendar")
        suffix = "-mask.png" if themed else ".png"
        stock = {expected_icon(ROOT / "system/assets" / (name + suffix), themed, palette): name
                 for name in sections}
        artwork = "mask.png" if themed else "icon.png"
        installed = {expected_icon(ROOT / "examples" / name / artwork, themed, palette): name
                     for name in apps}
        assert len(stock) == 6 and len(installed) == 4
        assert stock.keys().isdisjoint(installed)
        for language in ("ru", "en"):
            home = output / f"{language}-sections.ppm"
            background = rgb(palette["background"])
            labels = {}
            rows = check_icons(home, stock, background, labels)
            shifted = output / f"{language}-sections-last.ppm"
            more = check_icons(shifted, stock, background, labels)
            assert list(rows)[2:] == list(more)[:-2]
            assert rows.keys() | more.keys() == set(sections)
            user = check_icons(output / f"{language}-apps.ppm", installed, background, labels)
            assert user.keys() == set(apps) and len(labels) == 10
            if "clock" not in rows:
                home, rows = shifted, more
            # Only the chooser row reacts to contact. Cancellation restores every pixel.
            with Image.open(home) as idle, Image.open(output / f"{language}-pressed.ppm") as down:
                bounds = ImageChops.difference(idle, down).getbbox()
                y = rows["clock"]
                assert bounds and y <= bounds[1] < bounds[3] <= y + 56, (home, y, bounds)
                with Image.open(output / f"{language}-cancelled.ppm") as cancelled:
                    assert not ImageChops.difference(idle, cancelled).getbbox(), home
