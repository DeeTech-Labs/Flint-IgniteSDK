"""Build the local VSIX with Python's standard library and the SDK's canonical schema."""

import json
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
BUILD = ROOT / 'build' / 'vscode'
PACKAGE = json.loads((HERE / 'package.json').read_text(encoding='utf-8'))


def grammar():
    api = json.loads((HERE / 'api.json').read_text(encoding='utf-8'))
    names = '|'.join(name.replace('.', r'\.') for name in api)
    return json.dumps({
        'scopeName': 'flint.ignite.lua',
        'injectionSelector': 'L:source.lua -comment -string',
        'patterns': [{
            'match': rf'\bignite\.(?:{names})\b',
            'name': 'support.function.ignite.lua',
        }],
    }, indent=2)


def package():
    BUILD.mkdir(parents=True, exist_ok=True)
    output = BUILD / (PACKAGE['name'] + '.vsix')
    manifest = """<?xml version="1.0" encoding="utf-8"?>
<PackageManifest Version="2.0.0" xmlns="http://schemas.microsoft.com/developer/vsx-schema/2011">
  <Metadata>
    <Identity Language="en-US" Id="{name}" Version="{version}" Publisher="{publisher}"/>
    <DisplayName>{displayName}</DisplayName>
    <Description>{description}</Description>
    <Properties>
      <Property Id="Microsoft.VisualStudio.Code.Engine" Value="{engines[vscode]}"/>
    </Properties>
  </Metadata>
  <Installation><InstallationTarget Id="Microsoft.VisualStudio.Code"/></Installation>
  <Dependencies/>
  <Assets>
    <Asset Type="Microsoft.VisualStudio.Code.Manifest" Path="extension/package.json" Addressable="true"/>
  </Assets>
</PackageManifest>""".format(**PACKAGE)
    types = """<?xml version="1.0" encoding="utf-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension="json" ContentType="application/json"/>
  <Default Extension="js" ContentType="application/javascript"/>
  <Default Extension="txt" ContentType="text/plain"/>
  <Default Extension="vsixmanifest" ContentType="text/xml"/>
  <Override PartName="/extension/LICENSE" ContentType="text/plain"/>
  <Override PartName="/extension/NOTICE" ContentType="text/plain"/>
</Types>"""
    with zipfile.ZipFile(output, 'w', compression=zipfile.ZIP_DEFLATED) as archive:
        archive.writestr('extension.vsixmanifest', manifest)
        archive.writestr('[Content_Types].xml', types)
        archive.writestr('extension/ignite.tmLanguage.json', grammar())
        archive.write(ROOT / 'spec/project.schema.json', 'extension/project.schema.json')
        for name in ('extension.js', 'ignite.js', 'api.json', 'package.json'):
            archive.write(HERE / name, 'extension/' + name)
        for name in ('LICENSE', 'NOTICE', 'LICENSES/PolyForm-Noncommercial-1.0.0.txt',
                     'LICENSES/Apache-2.0.txt'):
            archive.write(ROOT / name, 'extension/' + name)
    print(output)


if __name__ == '__main__':
    package()
