import json
import hashlib
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from compile_ignite import compile_project
from build_system import main as unused


def refresh_digest(package):
    package[32:64] = bytes(32)
    package[32:64] = hashlib.sha256(package).digest()


def launcher_variants(root):
    launcher = json.loads((ROOT / "system/launcher.json").read_text(encoding="utf-8"))
    app = launcher["components"][0]
    app["ui"] = [{"kind": "rect", "w": 280, "h": 240},
                 {"kind": "text", "text": "${app.row0}"}]
    app["logic"] = {"language": "lua", "path": "counter.lua"}
    # Global state detects VM reuse, and the counter detects a reused closure.
    counter = """
opens = (opens or 0) + 1
local n = 0
local function draw() ignite.value('row0', '%s' .. opens .. ':' .. n) end
return {update=draw, event=function(k) if k=='press' then n=n+1; draw() end end}
"""
    for name in ("A", "B", "large"):
        # Distinct string constants alone exceed the 8 KiB dump limit.
        prefix = ""
        if name == "large":
            constants = ",".join(repr(c * 1700) for c in "abcde")
            prefix = "local data={" + constants + "}\n"
        (root / "counter.lua").write_text(prefix + counter % name, encoding="utf-8")
        package = compile_project(launcher, root)
        (root / f"launcher-{name}.ignit").write_bytes(package)
        if name == "A":
            # A correctly hashed package must still reject a binary Lua section.
            binary = bytearray(package)
            count = struct.unpack_from("<I", binary, 20)[0]
            entries = struct.iter_unpack("<IHHIIII", binary[64:64 + count * 24])
            start = next(entry[3] for entry in entries if entry[1] == 5)
            binary[start:start + 4] = b"\x1bLua"
            refresh_digest(binary)
            (root / "launcher-binary.ignit").write_bytes(binary)


def main():
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        (root / "factory").mkdir()
        (root / "store").mkdir()
        for path in (ROOT / "system").glob("*.json"):
            if path.stem != "monitor":
                (root / "factory" / f"{path.stem}.ignit").write_bytes(
                    compile_project(
                        json.loads(path.read_text(encoding="utf-8")), path.parent
                    )
                )
        project = json.loads(
            (ROOT / "examples/pc-monitor/project.json").read_text(encoding="utf-8")
        )
        project["id"] = "test.monitor"
        (root / "v1.ignit").write_bytes(compile_project(project, root))
        malformed = bytearray((root / "v1.ignit").read_bytes())
        ui_offset = struct.unpack_from("<I", malformed, 96)[0]
        struct.pack_into(">H", malformed, ui_offset + 4, 320)
        struct.pack_into(">H", malformed, ui_offset + 16, 320)
        refresh_digest(malformed)
        (root / "bad-canvas.ignit").write_bytes(malformed)
        launcher_variants(root)
        project["version"] = 2
        (root / "v2.ignit").write_bytes(compile_project(project, root))
        project["id"] = "system.clock"
        project["version"] = 100
        (root / "spoof.ignit").write_bytes(compile_project(project, root))
        project["id"] = "test.monitor"
        project["version"] = 3
        project["components"][0]["ui"][0]["w"] = 279
        try:
            compile_project(project, root)
        except ValueError:
            pass
        else:
            raise AssertionError("invalid UI accepted")
        # User font and image fixtures exercise lazy resource reading and custom rendering.
        from PIL import Image

        image = Image.new("RGB", (16, 16), (240, 40, 20))
        image.save(root / "icon.png")
        font = ROOT / "tests/assets/Lato-Regular.ttf"
        custom = {
            'id': 'test.resources',
            'name': 'Resources',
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
                        },
                        {
                            'kind': 'text',
                            'x': 50,
                            'y': 80,
                            'font': 4,
                            'text': 'Test',
                            'color': '#ffffff'
                        },
                        {
                            'kind': 'image',
                            'x': 4,
                            'y': 4,
                            'w': 16,
                            'h': 16,
                            'resource': 5
                        }
                    ],
                    'capabilities': 3,
                    'permissions': ['ui.render', 'ui.resources'],
                    'budget': {
                        'internal': 24576,
                        'external': 0,
                        'instructions': 4096
                    }
                }
            ],
            'resources': [
                {
                    'id': 4,
                    'path': 'font.ttf',
                    'format': 'font',
                    'size': 20,
                    'characters': 'Test'
                },
                {
                    'id': 5,
                    'path': 'icon.png',
                    'format': 'image'
                }
            ]
        }
        (root / "font.ttf").write_bytes(font.read_bytes())
        (root / "resources.ignit").write_bytes(compile_project(custom, root))
        custom["version"] = 2
        Image.new("RGB", (16, 16), (10, 80, 220)).save(root / "icon.png")
        (root / "resources2.ignit").write_bytes(compile_project(custom, root))
        theme = json.loads((ROOT / "system/theme.json").read_text(encoding="utf-8"))
        theme["id"] = "demo.theme"
        for version in (1, 2):
            theme["version"] = version
            theme["components"][0]["values"]["background"] = str(version) * 4
            (root / f"theme{version}.ignit").write_bytes(compile_project(theme, root))
        bindings = {
            'id': 'test.bindings',
            'name': 'Bindings',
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
                        },
                        {
                            'kind': 'text',
                            'text': 'X${input}Y:${resource:6}:${missing}',
                            'color': '#ffffff'
                        }
                    ],
                    'permissions': ['ui.render', 'ui.resources'],
                    'budget': {
                        'internal': 24576,
                        'external': 0,
                        'instructions': 4096
                    },
                    'capabilities': 1
                }
            ],
            'resources': [
                {
                    'id': 6,
                    'path': 'value.txt'
                }
            ]
        }
        (root / "value.txt").write_text("resource", encoding="utf-8")
        (root / "bindings.ignit").write_bytes(compile_project(bindings, root))
        # User watchfaces retain the HH:MM contract and cannot see factory-only fields.
        custom_clock = {
            "id": "test.clock", "name": "User clock", "publisher": "tests", "version": 1,
            "components": [{
                "id": "main", "type": "watchface", "role": "clock",
                "ui": [{"kind": "rect", "w": 280, "h": 240},
                       {"kind": "text", "text": "${time.read}|${time.date}|${clock.minutes}|${clock.seconds}"}],
                "permissions": ["ui.render", "time.read"], "capabilities": 1,
                "budget": {"internal": 24576, "external": 0, "instructions": 4096}
            }]
        }
        (root / "user-clock.ignit").write_bytes(compile_project(custom_clock, root))
        subprocess.run([sys.argv[1], str(root)], check=True)


if __name__ == "__main__":
    main()
