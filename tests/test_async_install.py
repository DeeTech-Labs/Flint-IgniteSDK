from generated_paths import FACTORY_DIR, EXAMPLES_DIR
import json
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from build_package import build, TYPES
from compile_ignite import compile_project

with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    counter = EXAMPLES_DIR / "counter/sample.ignit"
    project = json.loads((ROOT / "examples/pc-monitor/project.json").read_text(encoding="utf-8"))
    project["id"] = "test.bulk"
    data = compile_project(project, ROOT / "examples/pc-monitor")
    names = {value: key for key, value in TYPES.items()}
    def padded(data):
        sections = []
        for index in range(struct.unpack_from("<I", data, 20)[0]):
            ident, kind, _, offset, size, _, _ = struct.unpack_from("<IHHIIII", data, 64 + index * 24)
            sections.append((ident, names[kind], data[offset:offset + size]))
        sections.append((10000, "resource", bytes(range(256)) * 2800))
        return build(sections)
    bulk = root / "bulk.ignit"
    bulk.write_bytes(padded(data))
    updated = json.loads((ROOT / "examples/counter/project.json").read_text(encoding="utf-8"))
    updated["version"] = 2
    updated["components"][0]["budget"]["external"] = 1024
    counter_update = root / "counter-update.ignit"
    counter_update.write_bytes(padded(compile_project(updated, ROOT / "examples/counter")))
    updated["version"] = 3
    updated["components"][0]["budget"]["external"] = 0
    compatible = root / "counter-compatible.ignit"
    compatible.write_bytes(compile_project(updated, ROOT / "examples/counter"))
    updated["publisher"] = "other"
    foreign = root / "counter-foreign.ignit"
    foreign.write_bytes(compile_project(updated, ROOT / "examples/counter"))
    service = ROOT / "examples/thermometer-service"
    worker = json.loads((service / "project.json").read_text(encoding="utf-8"))
    worker["version"] = 2
    service_update = root / "service-update.ignit"
    service_update.write_bytes(compile_project(worker, service))
    worker["id"] = "test.other"
    other = root / "other.ignit"
    other.write_bytes(compile_project(worker, service))
    subprocess.run([sys.argv[1], str(root / "store"), str(FACTORY_DIR),
                    str(counter), str(bulk), str(counter_update), str(compatible), str(foreign),
                    str(EXAMPLES_DIR / "thermometer-service/sample.ignit"), str(service_update),
                    str(other)],
                   check=True, timeout=30)
