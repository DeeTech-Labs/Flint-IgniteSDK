"""Build isolated chooser fixtures. Optional external packages stay outside the SDK."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from PIL import Image, ImageChops

from generated_paths import EXAMPLES_DIR, FACTORY_DIR, ROOT

sys.path.insert(0, str(ROOT / 'tools'))
from compile_ignite import compile_project


def fixture(directory, name, count, role='clock', overflow=False):
    components = [{
        'id': f'face-{i}', 'type': 'watchface', 'role': role, 'capabilities': 1,
        'permissions': ['ui.render', 'time.read'],
        'budget': {'internal': 16384, 'external': 0, 'instructions': 4096},
        'ui': [{'kind': 'rect', 'w': 280, 'h': 240, 'color': '#101020'},
               {'kind': 'text', 'x': 140, 'y': 120, 'center': True,
                'text': str(i) + ' ${time.read}', 'color': '#ffffff'}],
    } for i in range(count)]
    if overflow:
        # Valid template, but the Russian binding expands beyond 192 bytes at render time.
        components[0]['permissions'].append('system.locale.read')
        components[0]['ui'][1]['text'] = '${locale:sync_time}' * 8
    project = {'id': 'test.' + name, 'name': 'Часы ' + 'Я' * 37, 'version': 1,
               'publisher': 'tests', 'components': components}
    path = directory / (name + '.ignit')
    path.write_bytes(compile_project(project, directory))
    return path


def scripted_face(directory):
    (directory / 'main.lua').write_text("""
return {
    update = function(dt)
        if dt == 0 then
            local utc = ignite.read('time.read')
            local zone = ignite.read('system.settings.read','utc_offset_minutes')
            local profile = ignite.read('system.info')
            local source, err = ignite.read('system.settings.read','time_source')
            if not utc or not zone then
                ignite.value('touch','clock missing')
            elseif profile then
                ignite.value('touch',source == 'companion' and err == 0 and 'idle' or 'wrong source')
            else
                -- This is the isolated preview. Declarations alone cannot enable writes
                -- or access to unrelated settings, even with a foreground app installed.
                local setting = ignite.read('system.settings.read','show_seconds')
                local result = ignite.storage_set('probe','denied')
                local isolated = not setting and result == 4 and not source and err == 4
                ignite.value('touch',isolated and 'snapshot ' .. zone or 'leak')
            end
            ignite.schedule(0)
        end
    end,
    event = function(kind)
        if kind == 'touch_up' then ignite.value('touch', 'released') end
    end
}
""", encoding='utf-8')
    component = {
        'id': 'main', 'type': 'watchface', 'role': 'clock', 'capabilities': 2241,
        'app_api': 1, 'logic': {'language': 'lua', 'path': 'main.lua'},
        'permissions': ['ui.render', 'input.focused', 'time.timer.create', 'time.read',
                        'system.info', 'system.settings.read', 'storage.private'],
        'budget': {'internal': 49152, 'external': 0, 'instructions': 4096},
        'ui': [{'kind': 'rect', 'w': 280, 'h': 240, 'color': '#101020'},
               {'kind': 'text', 'x': 40, 'y': 60, 'text': '${app.touch}'},
               {'kind': 'text', 'x': 40, 'y': 110, 'text': ' ${time.read} ${time.date}'},
               {'kind': 'text', 'x': 40, 'y': 160,
                'text': ' UTC ${settings:utc_offset} S ${settings:show_seconds}'}],
    }
    # The two apps in the same user package have different permission declarations.
    (directory / 'source.lua').write_text("""
return {update = function()
    local source, err = ignite.read('system.settings.read','time_source')
    ignite.value('source',source or err)
end}
""", encoding='utf-8')
    probe = {
        'id': 'source', 'type': 'app', 'capabilities': 65, 'app_api': 1,
        'logic': {'language': 'lua', 'path': 'source.lua'},
        'permissions': ['ui.render', 'system.settings.read'],
        'budget': {'internal': 49152, 'external': 0, 'instructions': 4096},
        'ui': [{'kind': 'rect', 'w': 280, 'h': 240},
               {'kind': 'text', 'text': '${app.source}'}]}
    denied = dict(probe, id='denied', permissions=['ui.render'])
    project = {'id': 'test.interactive', 'name': 'Interactive', 'publisher': 'tests',
               'version': 1, 'components': [component, probe, denied]}
    (directory / 'script.ignit').write_bytes(compile_project(project, directory))


def format_settings_probe(directory):
    # Exercise the factory Settings bridge independently of the page layout.
    (directory / 'format.lua').write_text("""
local keys = {'hour_format','date_format','week_start'}
local function read(i) return ignite.read('system.settings.read',keys[i]) end
return {update=function()
    ignite.value('formats',read(1)..'/'..read(2)..'/'..read(3))
end, event=function(k,i)
    if k=='release' then ignite.action('system',keys[i]) end
end}
""", encoding='utf-8')
    component = {
        'id': 'main', 'type': 'app', 'role': 'settings', 'capabilities': 4289,
        'app_api': 1, 'logic': {'language': 'lua', 'path': 'format.lua'},
        'permissions': ['ui.render', 'system.settings.read', 'ui.navigation', 'input.focused'],
        'budget': {'internal': 49152, 'external': 0, 'instructions': 4096},
        'ui': [{'kind': 'rect', 'w': 280, 'h': 240},
               {'kind': 'text', 'text': '${app.formats}'}]}
    project = {'id': 'system.settings', 'name': 'Settings probe', 'publisher': 'tests',
               'version': 1, 'components': [component]}
    (directory / 'settings-probe.ignit').write_bytes(compile_project(project, directory))


def exercise(output, samples=None):
    output.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=output) as work:
        root = Path(work)
        factory = root / 'factory'
        factory.mkdir()
        for name in ('clock', 'locale', 'locale-ru', 'theme', 'status', 'watchfaces'):
            src = FACTORY_DIR / (name + '.ignit')
            shutil.copyfile(src, factory / src.name)
        if sys.argv[3] == '1':
            shutil.copyfile(FACTORY_DIR / 'boot.ignit', factory / 'boot.ignit')
        fixture(root, 'other', 1, role='none')
        fixture(root, 'overflow', 1, overflow=True)
        starter = root / 'starter'
        subprocess.run([sys.executable, ROOT / 'tools/ignite.py', 'init', starter,
                        '--id', 'demo.clock', '--publisher', 'demo'], check=True)
        project = json.loads((starter / 'project.json').read_text(encoding='utf-8'))
        (root / 'starter.ignit').write_bytes(compile_project(project, starter))
        scripted_face(root)
        format_settings_probe(root)
        if samples is None:
            samples = [fixture(root, 'many', 14)]
        elif len(samples) not in (8, 10):
            raise RuntimeError('Expected eight or ten face packages')
        subprocess.run([sys.argv[1], root, output, *samples], check=True)
    for lang in ("ru", "en"):
        with Image.open(output / f"{lang}-approximate.ppm") as actual, \
                Image.open(ROOT / "docs" / lang / "clock-approximate.png") as expected:
            assert actual.size == expected.size == (280, 240)
            assert actual.tobytes() == expected.convert("RGB").tobytes()
        # An approximate clock adds a single line below the existing date, time and period.
        with Image.open(output / f"{lang}-approximate.ppm") as approximate, \
                Image.open(output / "trusted-midnight.ppm") as trusted:
            bounds = ImageChops.difference(approximate, trusted).getbbox()
            assert bounds and bounds[0] >= 40 and bounds[1] >= 199
            assert bounds[2] <= 240 and bounds[3] <= 220
    with Image.open(output / "only-stock.ppm") as idle, Image.open(output / "back-pressed.ppm") as down:
        assert ImageChops.difference(idle, down).getbbox() == (14, 10, 52, 48)


output = Path(sys.argv[2])
external = os.getenv('FLINT_TEST_FACES')
exercise(output, sorted(Path(external).glob('face-*.ignit')) if external else None)
# Compare full-screen previews with active faces for each supported SDK project.
lua = sys.argv[3] == '1'
faces = [p for p in sorted(EXAMPLES_DIR.glob('face-*/sample.ignit'))
         if lua or not (ROOT / 'examples' / p.parent.name / 'main.lua').exists()]
assert len(faces) == (10 if lua else 8)
exercise(output / 'collection', faces)
