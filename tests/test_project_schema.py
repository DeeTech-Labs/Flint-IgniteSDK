"""Editor schema checks. Run with the host-only Python jsonschema package."""

import json
import sys
import unittest
from pathlib import Path

from jsonschema import Draft202012Validator

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import compile_ignite


def read(path):
    return json.loads((ROOT / path).read_text(encoding="utf-8"))


class ProjectSchemaTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.schema = read("spec/project.schema.json")
        Draft202012Validator.check_schema(cls.schema)
        cls.validator = Draft202012Validator(cls.schema)

    def test_registry_and_compiler_names(self):
        definitions = self.schema["$defs"]
        properties = definitions["component"]["properties"]
        self.assertCountEqual(properties["type"]["enum"], compile_ignite.COMPONENTS)
        self.assertCountEqual(properties["role"]["enum"], compile_ignite.ROLES)
        registry = read("spec/permissions.json")
        names = [name for group in registry.values() if isinstance(group, list) for name in group]
        self.assertCountEqual(definitions["permissionId"]["enum"], names)

    def test_projects(self):
        projects = sorted(ROOT.glob("examples/**/project.json")) + sorted(ROOT.glob("system/*.json"))
        self.assertTrue(projects)
        for path in projects:
            with self.subTest(path=path):
                self.validator.validate(read(path))

    def test_root_and_following_rectangles(self):
        directory = ROOT / "examples/counter"
        project = read(directory / "project.json")
        self.validator.validate(project)
        compile_ignite.compile_project(project, directory)

        ui = project["components"][0]["ui"]
        for index in (0, 1):
            original = ui[index]
            for node, error in [
                ({"w": 280, "h": 240}, KeyError),
                (original | {"id": 42}, ValueError),
                (original | {"overflow": "clip"}, ValueError),
            ]:
                with self.subTest(index=index, node=node):
                    ui[index] = node
                    with self.assertRaises(error):
                        compile_ignite.compile_project(project, directory)
                    self.assertFalse(self.validator.is_valid(project))
            ui[index] = original
            self.reject_changes(project, [(original, {"color": 123}), (original, {"unknown": 1})])

        self.reject_changes(project, [(ui[0], {"kind": "rounded"}), (ui[0], {"x": 1}),
                                      (ui[0], {"y": 1}), (ui[0], {"h": 239})])

        for root in (None, {"kind": "rect", "w": 280}, {"kind": "rect", "h": 240}):
            with self.subTest(root=root):
                ui[0] = root
                self.assertFalse(self.validator.is_valid(project))

    def test_values_limits(self):
        pairs = {str(i): "" for i in range(64)}
        for name in ("theme", "locale-ru"):
            project = read(f"system/{name}.json")
            component = project["components"][0]
            for values in ({}, pairs, {"k" * 64: "x" * 192}, {"я" * 32: "Ю" * 96}):
                with self.subTest(name=name, valid=values):
                    component["values"] = values
                    self.validator.validate(project)
                    compile_ignite.compile_project(project, ROOT / "system")
            for values in (pairs | {"extra": ""}, {"": "text"}, {"k" * 65: ""},
                           {"key": "x" * 193}, {"key": 1}, {"key": "a\0b"}, []):
                with self.subTest(name=name, invalid=values):
                    component["values"] = values
                    self.assertFalse(self.validator.is_valid(project))
                    with self.assertRaises(ValueError):
                        compile_ignite.compile_project(project, ROOT / "system")

            # JSON Schema measures code points. The binary reader limits UTF-8 bytes.
            for values, limit in (({"я" * 32 + "!": ""}, 64), ({"key": "Ю" * 96 + "!"}, 192)):
                with self.subTest(name=name, limit=limit):
                    component["values"] = values
                    with self.assertRaisesRegex(ValueError, f"{limit} UTF-8 bytes"):
                        compile_ignite.compile_project(project, ROOT / "system")

    def test_values_section_includes_count_and_length_prefixes(self):
        # 2-byte count + 20 * (2 + 2 + 2 + 192) + (2 + 2 + 2 + 128) = 4096.
        for name in ("theme", "locale-ru"):
            with self.subTest(name=name):
                project = read(f"system/{name}.json")
                values = {f"{i:02}": "я" * 96 for i in range(20)}
                values["20"] = "Ю" * 64
                project["components"][0]["values"] = values
                self.validator.validate(project)
                compile_ignite.compile_project(project, ROOT / "system")
                values["20"] += "!"
                with self.assertRaisesRegex(ValueError, "4096 bytes"):
                    compile_ignite.compile_project(project, ROOT / "system")

    def test_invalid_projects(self):
        project = read("examples/counter/project.json")
        component = project["components"][0]
        service_project = read("examples/thermometer-service/project.json")
        service = service_project["components"][1]
        icons = read("examples/icons/project.json")
        self.reject_changes(project, [
            (project, {"$schema": "local.json"}),
            (project, {"id": "bad..id"}),
            (project, {"publisher": "publisher."}),
            (project, {"id": "a" * 65}),
            (project, {"version": 0}),
            (project, {"components": [component] * 33}),
            (component, {"type": "unknown"}),
            (component, {"role": "unknown"}),
            (component, {"section": 1}),
            (component, {"values": {}}),
            (component, {"capabilities": 1}),
            (component, {"app_api": True}),
            (component, {"app_api": 0, "ipc_api": 1}),
            (component, {"permissions": ["unknown.permission"]}),
            (component, {"permissions": [{"id": "time.read", "extra": 1}]}),
            (component, {"permissions": ["time.read", "time.read"]}),
            (component, {"permissions": ["app.background.autostart"]}),
            (component["budget"], {"internal": 49151}),
            (component["budget"], {"instructions": 100001}),
            (component["logic"], {"language": "python"}),
            (component["logic"], {"includes": ["part.lua"] * 9}),
            (component["logic"], {"path": ""}),
            (component["ui"][0], {"w": 279}),
            (component["ui"][1], {"id": "bad-name"}),
            (component["ui"][1], {"overflow": "clip"}),
            (component["ui"][2], {"overflow": "wrap"}),
            (component["ui"][2], {"text": "a" * 193}),
            (component["ui"][2], {"color": "theme.unknown"}),
            (component, {"ui": component["ui"] * 9}),
        ])
        self.reject_changes(service_project, [
            (service_project, {"components": [service, service]}),
            (service, {"permissions": []}),
            (service, {"permissions": ["app.background.execute", "ui.render"]}),
            (service, {"permissions": ["app.background.execute", {"id": "input.focused"}]}),
            (service, {"ui": component["ui"]}),
            (service, {"section": 2}),
        ])
        self.reject_changes(icons, [
            (icons, {"icons": {"mask": 101}}),
            (icons["resources"][0], {"size": [321, 48]}),
            (icons["resources"][0], {"preview": "other.png"}),
            (icons["resources"][0], {"representation": "A4"}),
            (icons["resources"][0], {"unknown": 1}),
            (icons, {"resources": [{"id": 3, "path": "font.ttf", "format": "font"}]}),
        ])
    def reject_changes(self, project, cases):
        for target, changes in cases:
            with self.subTest(changes=changes):
                original = target.copy()
                try:
                    target.update(changes)
                    self.assertFalse(self.validator.is_valid(project))
                finally:
                    target.clear()
                    target.update(original)

    def test_node_and_resource_variants(self):
        project = read("examples/counter/project.json")
        ui = project["components"][0]["ui"]
        ui.extend([
            {"kind": "line", "w": 10, "h": 20},
            {"kind": "bitmap", "bits": "ab" * 32, "scale": 2},
            {"kind": "catalog_icon", "w": 48, "h": 48},
        ])
        project["resources"] = [
            {"id": 3, "path": "font.ttf", "format": "font", "characters": "abc", "size": 20},
            {"id": 4, "path": "raw.bin"},
        ]
        self.validator.validate(project)
        self.reject_changes(project, [
            (ui[-2], {"scale": 7}),
            (ui[-2], {"bits": "ab" * 31}),
            (ui[-1], {"h": 47}),
            (project["resources"][0], {"size": [20, 20]}),
            (project["resources"][1], {"format": "unknown"}),
        ])

    def test_missing_required_fields(self):
        project = read("examples/counter/project.json")
        component = project["components"][0]
        for target, keys in [(project, ("id", "publisher", "name", "components")),
                             (component, ("id", "type", "permissions", "budget", "capabilities",
                                          "logic", "ui"))]:
            for key in keys:
                with self.subTest(key=key):
                    value = target.pop(key)
                    self.assertFalse(self.validator.is_valid(project))
                    target[key] = value


if __name__ == "__main__":
    unittest.main()
