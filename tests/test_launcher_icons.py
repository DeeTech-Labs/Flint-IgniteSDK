import json
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from compile_ignite import compile_project

with tempfile.TemporaryDirectory() as directory:
    root=Path(directory);factory=root/'factory';factory.mkdir()
    for source in (ROOT/'system').glob('*.json'):
        (factory/(source.stem+'.ignit')).write_bytes(compile_project(json.loads(source.read_text(encoding='utf-8')),source.parent))
    for name, appearance, mode in (('dark','dark','normal'), ('light','light','normal'),
                                   ('themed','light','themed')):
        theme=json.loads((ROOT/'system/theme.json').read_text(encoding='utf-8'))
        theme['id']='test.theme-'+name
        theme['components'][0]['id']='main'
        theme['components'][0]['values'].update(appearance=appearance,icons=mode)
        (factory/f'theme-{name}.ignit').write_bytes(compile_project(theme,root))
    # Real icon resources on every app, maximal IDs/components and varied UTF-8 labels.
    project=json.loads((ROOT/'examples/icons/project.json').read_text(encoding='utf-8'))
    project['components'][0]['id']='c'*64
    names=['Ш'*48,'W'*96,'時計'*16,'🕐'*24,'i'*96,'А'*48]
    for index in range(120):
        project['id']=f'app.{index:03d}.'+'x'*56
        project['name']=names[index%len(names)]
        (factory/f'app-{index:03d}.ignit').write_bytes(compile_project(project,ROOT/'examples/icons'))
    app = dict(type="app", permissions=["ui.render"], capabilities=1,
               budget=dict(internal=24576, external=0, instructions=4096),
               ui=[dict(kind="rect", w=280, h=240)])
    for package, label in [("test.clock", "時計"), ("test.spaces", "   ")]:
        item = dict(id=package, publisher="studio", name=label, version=1,
                    components=[dict(app, id="main")])
        (factory/(package+".ignit")).write_bytes(compile_project(item, root))
    mixed = dict(id="sample.notes", publisher="studio", name="Notebook", version=2147483649,
                 components=[dict(app, id="notes"), dict(app, id="lists"),
                             dict(app, id="face", type="watchface", role="clock")])
    (root/"mixed.ignit").write_bytes(compile_project(mixed, root))
    output=Path(sys.argv[2]);output.parent.mkdir(parents=True,exist_ok=True)
    subprocess.run([sys.argv[1],str(root/'store'),str(factory),str(output)],check=True,timeout=30)
