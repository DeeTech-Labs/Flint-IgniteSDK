"""Host-side UI profiling commands for the Ignite CLI."""

import json
import subprocess

from compile_ignite import identifier

SCHEMA = "ignite.ui-profile.v1"
NUMERIC_SETTINGS = {"contract_revision", "pointer_bytes", "width", "height", "frames", "step_ms", "press_every"}
COUNTERS = {
    "scene_count", "paint_count", "logic_count", "invalidated_frames", "unchanged_frames",
    "full_frames", "dirty_pixels", "max_update_pixels", "scene_ops", "max_scene_ops", "paint_ops",
    "runtime_resident_bytes", "runtime_native_heap_estimate", "runtime_native_peak_estimate",
    "lua_used_bytes", "lua_peak_bytes", "resource_read_count", "resource_read_bytes",
    "resource_read_errors",
}
TIMINGS = {f"{phase}_{stat}_us" for phase in ("scene", "paint", "logic") for stat in ("total", "max")}


def publish(report, output):
    data = json.dumps(report, sort_keys=True, allow_nan=False)
    if output is None:
        print(data)
        return
    # Exclusive creation protects inputs and their aliases, including hard links,
    # without a check-then-open race. Finish validation before creating any file.
    with output.open("x", encoding="utf-8", newline="\n") as stream:
        stream.write(data + "\n")


def derived(simulation, metrics):
    frames = simulation["frames"]
    area = simulation["width"] * simulation["height"]
    pixels = metrics["dirty_pixels"]
    return {
        "dirty_percent": round(100 * pixels / (area * frames), 6),
        "update_dirty_percent": (round(100 * (pixels - area) / (area * (frames - 1)), 6)
                                 if frames > 1 else None),
        "simulated_paints_per_second": round(
            1000 * metrics["paint_count"] / (frames * simulation["step_ms"]), 6),
    }


def measure(args, command):
    command.append("--profile-timings" if args.host_timings else "--profile")
    result = subprocess.run(command, capture_output=True, text=True, encoding="utf-8")
    if result.returncode:
        raise ValueError(result.stderr.strip() or "cannot profile package (check package and runner)")
    report = json.loads(result.stdout)
    if not isinstance(report, dict):
        raise ValueError("invalid profile from ignite-run")
    report.update(schema=SCHEMA, hardware_measured=False)
    metrics = report["metrics"]
    if args.host_timings:
        report["host_timings"] = {key: metrics.pop(key) for key in TIMINGS}
    report["rates"] = validate_counters(report)
    return report


def unsigned(value, bits=64):
    return type(value) is int and 0 <= value < 2**bits


def validate_counters(report):
    identifier(report["id"])
    identifier(report["component"])
    simulation, metrics = report["simulation"], report["metrics"]
    if (not isinstance(simulation, dict) or set(simulation) != NUMERIC_SETTINGS | {"locale", "local_seconds"}
            or any(not unsigned(simulation[k], 32) for k in NUMERIC_SETTINGS)
            or any(simulation[k] == 0 for k in NUMERIC_SETTINGS if k != "press_every")
            or simulation["frames"] > 3600 or simulation["press_every"] > 3600
            or not unsigned(report["version"], 32) or not unsigned(report["pixel_hash"], 32)
            or type(report["scripted"]) is not bool):
        raise ValueError("invalid profile metadata")
    seconds = simulation["local_seconds"]
    locale = simulation["locale"]
    if (locale not in (None, "en", "ru")
            or (seconds is not None and (not unsigned(seconds) or seconds >= 86400))
            or (not report["scripted"] and (locale is None or seconds is None or simulation["press_every"]))):
        raise ValueError("invalid profile preview settings")
    if (not isinstance(metrics, dict) or set(metrics) != COUNTERS
            or any(not unsigned(v) for v in metrics.values())):
        raise ValueError("invalid profile counters")
    if "host_timings" in report:
        timings = report["host_timings"]
        if (not isinstance(timings, dict) or set(timings) != TIMINGS
                or any(not unsigned(v) for v in timings.values())):
            raise ValueError("invalid profile timings")
    frames = simulation["frames"]
    area = simulation["width"] * simulation["height"]
    paints = metrics["paint_count"]
    if (metrics["scene_count"] != frames or paints + metrics["unchanged_frames"] != frames
            or not 1 <= metrics["full_frames"] <= paints
            or not area * metrics["full_frames"] <= metrics["dirty_pixels"] <= area * paints
            or metrics["max_update_pixels"] > area or metrics["invalidated_frames"] > frames
            or metrics["logic_count"] > frames or metrics["lua_used_bytes"] > metrics["lua_peak_bytes"]
            or metrics["paint_ops"] > metrics["scene_ops"]):
        raise ValueError("inconsistent profile counters")
    return derived(simulation, metrics)


def read_profile(path):
    with path.open("rb") as stream:
        data = stream.read(16385)
    if len(data) > 16384:
        raise ValueError(f"{path}: profile exceeds 16 KiB")
    try:
        report = json.loads(data.decode("utf-8"))
    except (ValueError, RecursionError) as error:
        raise ValueError(f"{path}: invalid profile JSON") from error
    if (not isinstance(report, dict) or report.get("schema") != SCHEMA
            or report.get("hardware_measured") is not False):
        raise ValueError(f"{path}: expected {SCHEMA}")
    rates = validate_counters(report)
    if report["rates"] != rates:
        raise ValueError(f"{path}: inconsistent profile rates")
    report["rates"] = rates
    return report


def compare(args):
    before, after = read_profile(args.before), read_profile(args.after)
    if before["simulation"] != after["simulation"]:
        raise ValueError("profile simulation settings differ")
    # Compare only counters and calculated rates. Timings vary independently of the workload.
    delta = {key: after["metrics"][key] - before["metrics"][key] for key in COUNTERS}
    for key, value in before["rates"].items():
        delta[key] = None if value is None else round(after["rates"][key] - value, 6)
    identity = ("id", "component", "version", "scripted", "pixel_hash")
    return {
        "schema": "ignite.ui-profile-diff.v1", "hardware_measured": False,
        "simulation": before["simulation"],
        "before": {key: before[key] for key in identity},
        "after": {key: after[key] for key in identity},
        "pixel_hash_changed": before["pixel_hash"] != after["pixel_hash"],
        "delta": delta,
    }
