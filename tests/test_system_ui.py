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
from spark_colors import alternate, check_ink
from flim import encode

with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    factory = root / 'factory'
    factory.mkdir()
    for source in (ROOT / 'system').glob('*.json'):
        # This fixture exercises exactly two factory tiles before adding user apps.
        if source.stem in ('alarms', 'watchfaces'):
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
        if source.stem in ('settings', 'services', 'alarms', 'watchfaces'):
            continue
        project = json.loads(source.read_text(encoding='utf-8'))
        (empty / (source.stem + '.ignit')).write_bytes(compile_project(project, source.parent))
    subprocess.run([sys.argv[1], str(root / 'empty-store'), str(empty),
                    str(Path(sys.argv[2]) / 'empty')], check=True)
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

# Check rendered header pixels separately from touch targets exercised by the C++ drivers.
frames = Path(sys.argv[2])
with Image.open(frames / "en-launcher.ppm") as launcher:
    back = launcher.crop((0, 0, 58, 56))
    field = Image.new("RGB", back.size, back.getpixel((0, 0)))
    assert ImageChops.difference(back, field).getbbox() == (14, 10, 52, 48)
    for lang in ("en", "ru"):
        for screen in ("launcher", "settings", "services"):
            with Image.open(frames / f"{lang}-{screen}.ppm") as frame:
                assert frame.crop((0, 0, 58, 56)).tobytes() == back.tobytes(), (lang, screen)

for lang in ("en", "ru"):
    with Image.open(frames / f"{lang}-settings.ppm") as enabled:
        for zone, x in (("west", 178), ("east", 228)):
            name = f"{lang}-settings-{zone}"
            with Image.open(frames / f"{name}.ppm") as idle:
                assert idle.getpixel((x, 107)) != enabled.getpixel((x, 107)), name
                for phase in ("down", "up"):
                    with Image.open(frames / f"{name}-{phase}.ppm") as contact:
                        assert not ImageChops.difference(idle, contact).getbbox(), (name, phase)
    check_ink(frames, lang + "-settings", (63, 10, 207, 46), "text", "background")
    check_ink(frames, lang + "-settings-west", (157, 94, 199, 120), "muted", "background")
    check_ink(frames, lang + "-services", (14, 10, 52, 48), "accent", "surface")


def expected_icon(path, themed, palette):
    # Reproduce FLIM alpha compositing in the 5/6/5 channels before PPM expansion.
    def channels(value):
        n = int(palette[value], 16)
        return n >> 11, (n >> 5) & 63, n & 31

    paper, ink = channels("surface"), channels("accent")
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


def check_icons(frame, expected):
    # Filesystem order varies. Require every full 48x48 tile exactly once.
    pending = expected.copy()
    positions = [(50, 61), (182, 61), (50, 147), (182, 147)]
    with Image.open(frame) as image:
        for x, y in positions:
            tile = image.crop((x, y, x + 48, y + 48)).tobytes()
            assert tile in pending, (frame, x, y, list(pending.values()))
            del pending[tile]
    assert not pending


# Four factory tiles plus four installed apps. Installing all eight faces must
# not add tiles. Only the system.watchfaces app uses the stock clock glyph.
with tempfile.TemporaryDirectory(dir=ROOT / "temp") as work:
    directory = Path(work)
    catalog = directory / "factory"
    shutil.copytree(FACTORY_DIR, catalog)
    install = directory / "install"
    install.mkdir()
    apps = ("calendar", "calculator", "timer", "stopwatch")
    faces = sorted(EXAMPLES_DIR.glob("face-*/sample.ignit"))
    assert len(faces) == 8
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
        sections = ("clock", "settings", "services", "alarms")
        suffix = "-mask.png" if themed else ".png"
        stock = {expected_icon(ROOT / "system/assets" / (name + suffix), themed, palette): name
                 for name in sections}
        artwork = "mask.png" if themed else "icon.png"
        installed = {expected_icon(ROOT / "examples" / name / artwork, themed, palette): name
                     for name in apps}
        assert len(stock) == len(installed) == 4
        for language in ("ru", "en"):
            home = output / f"{language}-sections.ppm"
            check_icons(home, stock)
            check_icons(output / f"{language}-apps.ppm", installed)
            # The chooser contact changes exactly one card, never its neighbours.
            with Image.open(home) as idle, Image.open(output / f"{language}-pressed.ppm") as down:
                bounds = ImageChops.difference(idle, down).getbbox()
                assert bounds in [(x, y, x+124, y+80) for x in (12, 144) for y in (56, 142)]
