"""Build isolated chooser fixtures. Optional external packages stay outside the SDK."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from compile_ignite import compile_project


def fixture(directory, name, count, role='clock'):
    components = [{
        'id': f'face-{i}', 'type': 'watchface', 'role': role, 'capabilities': 1,
        'permissions': ['ui.render', 'time.read'],
        'budget': {'internal': 16384, 'external': 0, 'instructions': 4096},
        'ui': [{'kind': 'rect', 'w': 280, 'h': 240, 'color': '#101020'},
               {'kind': 'text', 'x': 140, 'y': 120, 'center': True,
                'text': str(i) + ' ${time.read}', 'color': '#ffffff'}],
    } for i in range(count)]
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
            ignite.value('touch', 'idle')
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
        'permissions': ['ui.render', 'input.focused', 'time.timer.create'],
        'budget': {'internal': 49152, 'external': 0, 'instructions': 4096},
        'ui': [{'kind': 'rect', 'w': 280, 'h': 240},
               {'kind': 'text', 'x': 40, 'y': 120, 'text': '${app.touch}'}],
    }
    project = {'id': 'test.interactive', 'name': 'Interactive', 'publisher': 'tests',
               'version': 1, 'components': [component]}
    (directory / 'script.ignit').write_bytes(compile_project(project, directory))


output = Path(sys.argv[2])
output.mkdir(exist_ok=True, parents=True)
with tempfile.TemporaryDirectory(dir=output) as work:
    root = Path(work)
    factory = root / 'factory'
    factory.mkdir()
    for name in ('clock', 'locale', 'locale-ru', 'theme', 'status'):
        src = Path(os.environ['FLINT_FACTORY_DIR']) / (name + '.ignit')
        shutil.copyfile(src, factory / src.name)
    fixture(root, 'other', 1, role='none')
    scripted_face(root)
    samples = [fixture(root, 'many', 14)]
    if external := os.getenv('FLINT_TEST_FACES'):
        samples = sorted(Path(external).glob('face-*.ignit'))
        if len(samples) != 8:
            raise RuntimeError('Expected eight external face packages')
    subprocess.run([sys.argv[1], root, output, *samples], check=True)
