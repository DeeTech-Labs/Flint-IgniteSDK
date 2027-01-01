"""Verify the packaged extension. Use --host to run the desktop integration suite."""

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path
from zipfile import ZipFile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
CLI = ROOT / 'build/sdk/bin/ignite'


def unpack(target):
    with ZipFile(ROOT / 'build/vscode/flint-ignite.vsix') as vsix:
        for name in ('extension.vsixmanifest', '[Content_Types].xml'):
            ET.fromstring(vsix.read(name))
        vsix.extractall(target)
    extension = target / 'extension'
    manifest = json.loads((extension / 'package.json').read_text(encoding='utf-8'))
    contributions = manifest['contributes']
    if contributions.get('jsonValidation'):
        raise ValueError('Ignite schema associations must be scoped to opted-in files')
    if (extension / 'project.schema.json').read_bytes() != (ROOT / 'spec/project.schema.json').read_bytes():
        raise ValueError('VSIX must include the canonical project schema')
    grammar, = contributions['grammars']
    syntax = json.loads((extension / grammar['path']).read_text(encoding='utf-8'))
    if grammar['injectTo'] != ['source.lua'] or grammar['scopeName'] != syntax['scopeName']:
        raise ValueError('Invalid Lua injection')
    for name in (manifest['main'], 'ignite.js', 'api.json', 'package.json'):
        if (extension / name).read_bytes() != (HERE / name).read_bytes():
            raise ValueError(f'Stale VSIX file: {name}')
    subprocess.run(['node', '--check', extension / manifest['main']], check=True)
    return extension


def run_host(extension, sandbox, scratch):
    code = shutil.which('code')
    if not code:
        raise RuntimeError('VS Code CLI is required for --host')
    workspace = sandbox / 'nested workspace'
    counter = workspace / 'apps' / 'counter with spaces'
    counter.mkdir(parents=True)
    for name in ('project.json', 'main.lua', 'scenario.json'):
        shutil.copyfile(ROOT / 'examples/counter' / name, counter / name)
    (workspace / 'project.json').write_text(json.dumps({
        'name': 'other', 'projectType': 'application', 'targets': {'build': {}},
    }), encoding='utf-8')
    settings = scratch / 'profile/User/settings.json'
    settings.parent.mkdir(parents=True)
    settings.write_text(json.dumps({
        'flintIgnite.cliPath': str(CLI), 'flintIgnite.pythonPath': sys.executable,
        'update.mode': 'none', 'extensions.autoUpdate': False, 'telemetry.telemetryLevel': 'off',
        'workbench.startupEditor': 'none',
    }), encoding='utf-8')
    # The workspace must not be able to redirect either executable.
    (workspace / '.vscode').mkdir()
    (workspace / '.vscode/settings.json').write_text(json.dumps({
        'flintIgnite.cliPath': str(workspace / 'ignite'),
        'flintIgnite.pythonPath': str(workspace / 'python'),
    }), encoding='utf-8')
    environment = os.environ.copy()
    environment.pop('VSCODE_IPC_HOOK_CLI', None)
    log = scratch / 'host.log'
    with log.open('wb') as stream:
        result = subprocess.run([
            code, '--wait', '--verbose', '--disable-gpu', '--disable-workspace-trust',
            '--user-data-dir', scratch / 'profile', '--extensions-dir', scratch / 'extensions',
            f'--extensionDevelopmentPath={extension}', f'--extensionTestsPath={HERE / "host.test.js"}',
            workspace,
        ], env=environment, stdout=stream, stderr=subprocess.STDOUT, timeout=180)
    if result.returncode or not (sandbox / 'host-passed').is_file():
        raise RuntimeError(f'Extension Host tests failed. See {log}')
    print('Ignite extension host checks passed')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host', action='store_true')
    args = parser.parse_args()
    scratch = ROOT / 'temp'
    scratch.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=ROOT / 'build', prefix='vsix-') as directory:
        sandbox = Path(directory)
        extension = unpack(sandbox)
        subprocess.run(['node', '--test', HERE / 'ignite.test.js'], check=True,
                       env=dict(os.environ, IGNITE_TEST_PYTHON=sys.executable))
        if args.host:
            run_host(extension, sandbox, Path(tempfile.mkdtemp(dir=scratch, prefix='code-')))


if __name__ == '__main__':
    main()
