"""Read-only diagnostics for checkout and installed Ignite tools."""

import hashlib
import json
import os
import platform
import subprocess
import sys
from pathlib import Path


def probe(path, tool):
    result = subprocess.run([str(path), "--doctor"], capture_output=True, timeout=5)
    if result.returncode:
        raise ValueError(f"exit {result.returncode}: {result.stderr[:300].decode(errors='replace')}")
    data = json.loads(result.stdout)
    if not isinstance(data, dict) or data.get("tool") != tool:
        raise ValueError(f"expected {tool} diagnostic response")
    for key in ("revision", "services", "permissions"):
        if type(data.get(key)) is not int or data[key] <= 0:
            raise ValueError(f"invalid {key}")
    digest = data.get("registry_digest")
    if (not isinstance(digest, str) or len(digest) != 64
            or any(c not in "0123456789abcdef" for c in digest)):
        raise ValueError("invalid registry digest")
    if type(data.get("lua")) is not bool:
        raise ValueError("missing Lua capability")
    if data.get("scenarios") is not (tool == "ignite-run"):
        raise ValueError("unexpected scenario capability")
    return data


def input_digest(directory, filenames):
    """Match CMake's SHA-256 over the ordered per-file hexadecimal digests."""
    hashes = hashlib.sha256()
    for filename in filenames:
        path = directory / filename
        if not path.is_file():
            raise ValueError(f"missing file {path}")
        digest = hashlib.sha256()
        with path.open("rb") as source:
            for chunk in iter(lambda: source.read(65536), b""):
                digest.update(chunk)
        hashes.update(digest.hexdigest().encode("ascii"))
    return hashes.hexdigest()


def diagnose(args, cli, watchface_project):
    directory = cli.parent
    root = directory.parent
    checkout = cli.name == "ignite.py"
    report = {"mode": "checkout" if checkout else "installed",
              "platform": platform.system(), "architecture": platform.machine(),
              "cli": str(directory), "checks": {}}
    checks = report["checks"]

    def record(name, detail, ok=True):
        checks[name] = {"ok": ok, "detail": detail}

    record("python", f"{sys.executable} {platform.python_version()} (requires 3.11+)",
           sys.version_info >= (3, 11) and os.access(sys.executable, os.X_OK))
    try:
        import PIL
        from PIL import Image, ImageDraw, ImageFont
        ImageDraw.Draw(Image.new("RGB", (1, 1)))
        ImageFont.load_default()
        record("pillow", f"{PIL.__version__} {PIL.__file__}")
    except Exception as error:
        record("pillow", str(error), False)

    compiler = directory / "compile_ignite.py"
    try:
        import build_package
        import compile_ignite
        for module in (compile_ignite, build_package):
            expected = directory / f"{module.__name__}.py"
            if Path(module.__file__).resolve() != expected.resolve() or not expected.is_file():
                raise ValueError(f"expected local module {expected}")
        if not callable(compile_ignite.compile_file) or not callable(build_package.build):
            raise ValueError("missing compiler entry point")
        package = compile_ignite.compile_project(watchface_project("demo.clock", "demo"), directory)
        revision = build_package.REVISION
        if type(revision) is not int or not 0 < revision <= 0xffffffff:
            raise ValueError("invalid compiler revision")
        if not isinstance(package, bytes) or not package:
            raise ValueError("compiler returned no package")
        record("compiler", str(compiler))
    except Exception as error:
        revision = None
        record("compiler", f"{compiler}: {error}", False)

    binaries = args.build_dir or directory
    native = {}
    paths = {}
    for name, tool, override in (("validator", "ignite-check", args.validator),
                                 ("simulator", "ignite-run", args.runner)):
        path = (override or binaries / (tool + (".exe" if os.name == "nt" else ""))).absolute()
        try:
            data = probe(path, tool)
            paths[name] = path
            native[name] = data
            record(name, str(path))
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            record(name, f"{path}: {error}", False)

    if "simulator" in native:
        simulator = native["simulator"]
        if "validator" in native and simulator["lua"] != native["validator"]["lua"]:
            path = checks["simulator"]["detail"]
            record("simulator", f"{path}: Lua support differs from the validator", False)
        report["simulator"] = {"lua": simulator["lua"], "scenarios": simulator["scenarios"]}
        try:
            providers = paths["simulator"].resolve().parent / "ignite-preview"
            digest = input_digest(providers, ("locale.ignit", "locale-ru.ignit", "theme.ignit"))
            if digest != simulator.get("preview_digest"):
                raise ValueError(f"preview packages in {providers} differ from the simulator build")
            record("preview", str(providers))
        except (OSError, ValueError) as error:
            record("preview", str(error), False)
    else:
        record("preview", "simulator unavailable", False)
    if revision is None:
        record("revision", "compiler unavailable", False)
    else:
        report["revision"] = f"0x{revision:08x}"
        mismatches = [name for name, data in native.items() if data["revision"] != revision]
        detail = report["revision"]
        if mismatches:
            detail += f" differs from {', '.join(mismatches)}"
        record("revision", detail, not mismatches)
    try:
        registry = None
        for name, data in native.items():
            current = {"services": data["services"], "permissions": data["permissions"],
                       "digest": data["registry_digest"]}
            if registry is not None and current != registry:
                raise ValueError(f"{name} registry differs from the validator")
            registry = current
        if registry is None:
            raise ValueError("no native tools available")
        report["registry"] = registry
        specs = ("permissions.json", "sensors.json", "services.json")
        if checkout and input_digest(root / "spec", specs) != registry["digest"]:
            raise ValueError("registry inputs differ from spec; rebuild the native tools")
        record("registry", f"{registry['services']} services, {registry['permissions']} permissions, "
               f"SHA-256 {registry['digest']}")
    except (OSError, ValueError) as error:
        record("registry", str(error), False)

    report["ok"] = all(item["ok"] for item in checks.values())
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print(f"Ignite {report['mode']} | {report['platform']} {report['architecture']} | {directory}")
        for name, item in checks.items():
            print(f"{'OK' if item['ok'] else 'FAIL'} {name}: {item['detail']}")
        if "simulator" in report:
            print(f"Scenarios: enabled | Lua: {'enabled' if report['simulator']['lua'] else 'disabled'}")
        if checkout and not args.build_dir and len(native) < 2:
            print("Set --build-dir to the directory containing ignite-check and ignite-run.")
    return 0 if report["ok"] else 1
