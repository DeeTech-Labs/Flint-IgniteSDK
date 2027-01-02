[Reproducible first application](APP-QUICKSTART.md) · [Lua API](LUA-API.md) · [Index](INDEX.md)

[Русский оригинал](../ru/SDK.md)

[Sensors, permissions and bounded Lua API](SENSORS.md)

# Flint IgniteSDK

The container builder rejects packages larger than 1 MiB (including the header and index) and manifests larger than 4096 bytes. Before writing headers, the service registry generator validates unique names and IDs, the ID range 1..65535, and the boolean type of `mutates`.

Standalone SDK and shared portable runtime for FlinT OS and Flint Flare.
Repository: https://github.com/DeeTech-Labs/Flint-IgniteSDK

## Build and install

The install prefix contains system sources under `share/FlintIgniteSDK/system`
and freshly built packages under `share/FlintIgniteSDK/factory`. Lua builds
include the [alarm editor](ALARMS.md). Without Lua, only declarative packages
are installed. The [face chooser](WATCHFACES.md), [quick settings](UI-LAYOUT.md)
and previously scheduled alerts remain available. Ordinary simulator previews
use a separate set of providers with the theme and two locales.

Requires CMake3.21+, C/C++20, Python3.11+ and Pillow in the selected interpreter
before configure, including factory generation without tests. Lua 5.4.9 is vendored with its upstream
license and verified archive digest; builds do not download an interpreter.

```sh
cmake -S . -B build/docs-sdk -DCMAKE_BUILD_TYPE=Debug
cmake --build build/docs-sdk --config Debug --parallel 2
ctest --test-dir build/docs-sdk -C Debug --output-on-failure
cmake --install build/docs-sdk --config Debug --prefix build/docs-installed
build/docs-installed/bin/ignite init build/my-clock --id demo.clock --publisher demo
build/docs-installed/bin/ignite build build/my-clock/project.json build/my-clock.ignit
build/docs-installed/bin/ignite check build/my-clock.ignit
build/docs-installed/bin/ignite run build/my-clock.ignit --time 12:34 --locale en --image build/my-clock.ppm
```

The installed SDK includes 25 example projects in `share/FlintIgniteSDK/examples/`.
The number of ready-to-run `sample.ignit` files depends on Lua support.

- **All builds** include nine packages for [Hello World](HELLO-WORLD.md) and eight [declarative watchfaces](WATCHFACES.md).
- **Lua builds** include 19 packages in total. The extra ten cover Classic, Orbit and eight apps — [Ignite Steps](MULTI-SCREEN.md), [Calculator](CALCULATOR.md), [Calendar](CALENDAR.md), [Stopwatch](STOPWATCH.md), [Timer](TIMER.md), [World Clock](WORLD-CLOCK.md), [Notes](NOTES.md) and [Device Info](DEVICE-INFO.md).
- [Six examples](VISUAL-EXAMPLES.md) ship as source projects in both builds. These are Counter, Icons, Text Layout, Sensors, Thermometer Service and PC Monitor.

Run `ignite doctor` to check a local installation. From a source checkout, specify the directory containing the built tools.

```sh
python3 tools/ignite.py doctor --build-dir build/docs-sdk
build/docs-installed/bin/ignite doctor --json
```

The CLI looks for `ignite-check` and `ignite-run` next to the resolved script, even when invoked through a symbolic link. Individual paths supplied with `--validator` and `--runner` override `--build-dir`. Doctor checks the active Python interpreter and Pillow, compiles the `ignite init` template in memory and queries both executables. It compares the contract revision and the numbers of services and permissions in the registries. It compares the SHA-256 fingerprints of the three registry inputs between tools and, in a checkout, against `spec`. Any byte change requires rebuilding the tools. The `preview` check compares the bundled theme and locale packages in `ignite-preview` against the simulator build. If a package is missing or changed, rebuild or reinstall the SDK. The report shows simulator support for scenarios and Lua. Builds with Lua disabled pass this check.

Use `--json` in CI. The `ok` field gives the overall result and `checks` provides a result and detail for each check. Exit codes are 0 for success, 1 for a failed check and 2 for invalid arguments. Diagnostics run locally without network access.

On Windows invoke the installed `ignite` script using Python. In a source checkout
pass `--validator build/docs-sdk/ignite-check` to `tools/ignite.py build/check`.
CLI reports and diagnostics use UTF-8 independently of the console code page.
Failed builds preserve the last successful package. The JSON report gives declared
budgets and runtime compatibility, not measured hardware fit, publisher authenticity,
market admission, or battery-life guarantees.

A project build writes only the package. The build tools reject output paths that alias
the project JSON, Lua files, includes or resources, including hard links.
To preview an image, run [`flim.py --preview` separately](FLIM.md).

## Preview an application or watchface

`ignite run` launches the selected component through Core, writes the final frame
as a 280×240 PPM and reports a JSON `pixel_hash` over RGB565 pixels. In a source
checkout pass `--runner build/docs-sdk/ignite-run`. Keep the `ignite-preview`
directory next to `ignite-run`. Both the build and installed SDK include this
directory with the factory theme and both locales.

- `--component ID` selects an `app` or `watchface`. The default is the first such
  component with Lua, or the first declarative screen if none uses Lua.
- `--time HH:MM` or `--time HH:MM:SS` sets the initial local time on 1 January 2025
  using a 24-hour clock and Core's default UTC+03:00 offset. Declarative screens
  start at 10:09 by default. Virtual time continues across scenario `reboot` steps.
  Reading time requires `time.read`.
- `--locale en` or `--locale ru` selects the system locale. Declarative previews
  with the bundled providers default to English. The `${locale:clock}` binding requires
  `system.locale.read`. If the scenario supplies a custom `--factory` directory,
  it must contain the requested locale.
- Without a scenario, the simulator takes `--frames` steps of 33 ms each (default 120,
  range 1–3600). By default, `run` sends no presses (`--press-every 0`).
  Set `--press-every N` (1–3600) to send a press at steps 0, N, 2N and so on.
  The selected component must use Lua and declare `input.focused` with an empty scope.
  Otherwise the command reports an error. Scenarios provide
  their own steps. Without the new options, Lua keeps its existing simulator
  time and locale behavior.

## Offline package storage

Supply `--factory`, `--storage-root` or both distinct directories. Point directly at the directory containing `.ref` files. Keep the snapshot offline and stable during inspection. Use direct paths without links or `..`.

```sh
build/docs-installed/bin/ignite storage --factory build/docs-installed/share/FlintIgniteSDK/factory
python3 tools/ignite.py storage --storage-root snapshot/.ignite-simulator --validator build/docs-sdk/ignite-check --json
```

The command counts logical bytes of top-level regular files. Physical LittleFS allocation and flash wear cannot be inferred from these sizes. The reader checks containers and manifests without launching applications, recovering storage or cleaning up files.

JSON `roots` gives separate totals per directory. `packages` breaks down the same bytes by ID. Add only the `total` values of distinct roots. `factory` counts bundled packages, `active` counts currently referenced objects and `rollback` counts distinct older versions from the same publisher. The current object's `.r.tmp` reference takes precedence. User objects matching an ID in the supplied factory directory count as `shadowed`. If the supplied factory scan is incomplete, other verified user objects count as `priority_unknown` because a factory package might take precedence. With `--storage-root` alone, `active` and `rollback` describe only that directory.

Reference files count as `references`. Attribution of `private` and `shared` data relies on filenames alone, without reading records.

Other categories cover upload files (`transfer`), system files (`system`), transaction remnants (`pending`) and remaining files (`unknown`), including unreferenced objects. Only factory packages and user objects selected by current or rollback references undergo integrity checks. Even a damaged unreferenced object counts as `unknown`. Exit 0 and `complete: true` describe byte accounting, not the integrity of every file. Read errors, damaged references or checked packages, snapshot changes, subdirectories and links produce a partial report with `complete: false`, `issues` counts and exit 1. Unsafe entries are skipped. Invalid arguments return 2.

## Package contents and CI limits

A theme or locale component can provide up to 64 entries in `values`. Each key must contain 1–64 UTF-8 bytes and each value 0–192 bytes. The complete encoded section, including the count and length fields, must fit in 4096 bytes. The compiler enforces byte limits after encoding.

Run `ignite inspect` to validate a snapshot with `ignite-check` and read the index after validation succeeds. The installed CLI finds the validator next to the script. In a checkout, specify its path with `--validator`. Lua packages require a Lua-enabled validator.

```sh
python3 tools/ignite.py inspect build/my-clock.ignit --validator build/docs-sdk/ignite-check
build/docs-installed/bin/ignite inspect build/my-clock.ignit --json --max-package-bytes 65536 --max-resource-bytes 32768
```

The table shows versions, components, scoped permissions, section offsets and sizes. The `layout` object accounts separately for the header, index, payload and padding. Resource size counts only `resource` sections. Each package budget field is the maximum declared by any component. These declarations do not measure actual usage.

Set inclusive limits with `--max-package-bytes`, `--max-resource-bytes`, `--max-internal-bytes`, `--max-external-bytes` and `--max-instructions`. The SDK limits of 1 MiB per package and 4096 bytes per manifest still apply. Exit code 0 indicates success. Exceeding a limit returns 1 with the complete report and an `exceeded` list. Read or validation failures return 1 with an `error` field in JSON. Invalid arguments return 2.

### Example upgrades

When changing a generated `examples/*/sample.ignit`, increase `version` in
`project.json`. The installer requires a higher version to replace an installed
package. Even a change to a capability, asset or compiler output counts.

On pull requests the Linux job with Lua builds the base examples using the base
commit's own generator. Run the same comparison from a current SDK build with
`python3 -B tools/check_example_upgrades.py build/base/examples build/generated/examples --validator build/ignite-check`.
The first directory must contain the base generator's `--examples-output`.

The check reads the binary FLM3 identity and compares complete package bytes by
`(id, publisher)`, even after a directory rename. Identical packages pass.
A lower version always fails. New and removed identities are listed separately,
including a publisher change. This does not authorize an in-place publisher change.
The current Lua-enabled `ignite-check` validates every generated example on both
sides. A validation error or duplicate ID within either set stops the check.
Factory comparison remains separate.

## Lua application

`components[].logic: {"language":"lua","path":"main.lua"}` selects an explicit text Lua section for that component. `budget`, `permissions`, `capabilities`, `app_api`, `sensor_api` and `ipc_api` also belong to the component; the package union grants no implicit runtime privileges. UI app/watchface and at most one service can use distinct sources and separate VMs. Each Lua VM declares 48..144 KiB and 1..100000 instructions, with source limited to 16 KiB; service admission is additionally constrained by the model quantum/pool. FLM3 and exact revision `0x20261115` require rebuilding all packages/consumers. Envelope/API/Companion versions remain 1. See [background services and migration](BACKGROUND-SERVICES.md).

The source returns a table with `update(dt_ms, pressed)`. It is called once at load
with zero elapsed time, then explicitly by Runtime or the Core scheduler. Elapsed
time is capped at 100 ms by Core. Input injection requires `input.focused`.
The first API intentionally exposes only:

- `ignite.set(node, property, integer)`: update x/y/w/h on supported own UI nodes.
  Nodes are one-based; the full-screen background is immutable. Bounds match the
  scene codec. Resource references and executable callbacks cannot be replaced.
- `ignite.value(key, integer)`: publish up to 16 values, used as `${app.key}` in text.
  Keys are 1..32 lowercase ASCII letters/digits/underscores; values are signed i32.

The VM has a counting allocator and instruction hook. No standard libraries,
filesystem, OS, debug, module loading, coroutines, dynamic loading or protected-call
helpers are exposed. Failures destroy the state; Core returns to its clock/recovery
path. This is an experimental sandbox, not a complete security audit. Instruction
count is not wall-clock time. Native allocations, source parsing, C stack and GC
latency still require measurement on the device.

```sh
build/docs-installed/bin/ignite build examples/flappy-bird/project.json build/game.ignit
build/docs-installed/bin/ignite run build/game.ignit --frames 120 --press-every 24 --image build/game.ppm
```

`run` is a deterministic headless simulation with optional synthetic presses and a final
PPM image; it is not an interactive game window. Flare's simulator uses the same
Core for timed updates. Physical game input is not wired in this stage.
Host builds enable Lua by default; `-DFLINT_ENABLE_LUA=OFF` tests the rejecting
configuration. Spark firmware enables the same source/limits via
`CONFIG_FLINT_LUA_RUNTIME`. The shared configuration limits nested C calls to 40;
firmware reserves a 32 KiB main-task stack. C++ bridge headers include `<climits>`
to preserve the C/C++ integer ABI on ESP-IDF's toolchain.

When changing the engine, limits or native bindings, test scene animation,
repeated app switches, execution and allocation limits, and recovery of the
factory clock on FlinT Spark. Keep raw device reports outside the repository
and summarize results in the pull request.

Authenticated Companion method 21 (`diagnostics`) returns integer-valued strings:
VM used/peak bytes, last logic error, and device-provided memory/stack/timing fields.
Timing maxima are cumulative since boot and include transitions/recovery; they do
not represent steady-state FPS or pure interpreter time. `tools/companion.py` is an
explicit USB development client (requires pyserial), not an app-accessible API.


## UI profiling

Use the watchface built above to measure a date change. The 31st step
crosses midnight. Repeat the workload as a control or rebuild the package
with your UI change before the second run.

```sh
mkdir -p temp
build/docs-installed/bin/ignite profile build/my-clock.ignit --component main --time 23:59:59 --locale ru --frames 31 --output temp/before.json
build/docs-installed/bin/ignite profile build/my-clock.ignit --component main --time 23:59:59 --locale ru --frames 31 --output temp/after.json
build/docs-installed/bin/ignite profile-diff temp/before.json temp/after.json
```

In a checkout, use `python3 tools/ignite.py profile` with
`--runner build/docs-sdk/ignite-run`. After installation on POSIX you can
put the SDK's `bin` directory on `PATH` and use `ignite profile` directly.
Keep `ignite-preview` next to the native runner.

Both commands print one JSON object to stdout by default. Use `--output FILE`
to create a new UTF-8 report. Choose a fresh name on each run. Existing
files, hard links and symlinks are rejected. Shell redirection with `>`
can truncate an input before the CLI starts. Errors go to stderr with
a nonzero exit code.

Each `profile` run uses a fresh Core and temporary storage. Its
`ignite.ui-profile.v1` report records the selected component and effective
preview settings. As with `run`, `--component ID` selects an app or watchface.
The default is the first Lua UI, then the first declarative UI if none uses Lua.
Declarative profiles also work with Lua disabled. `--time HH:MM[:SS]` and
`--locale en|ru` use the preview clock and bundled providers. The start
date is January 1, 2025 at UTC+03:00. Declarative defaults are 10:09 and
English. `simulation.local_seconds` counts seconds from local midnight,
including zero. For Lua, omitted time and locale are recorded as `null`.
`--frames` selects 1..3600 steps of 33 ms each (default 120).
`--press-every N` injects a press on steps 0, N, 2N and so on for Lua
components with `input.focused`. The range is 0..3600 with input disabled
by default (0). Profiling does not accept scenarios or produce a PPM.

| Report fields | Interpretation |
| --- | --- |
| `metrics.scene_count`, `invalidated_frames`, `paint_count` | The profiler requests a scene after every step. It counts refresh signals from `Core::tick` and calls to `Core::paint` for nonempty regions separately. |
| `full_frames`, `unchanged_frames`, `dirty_pixels` | The first frame covers the screen. Subsequent frames use the screen-clipped bounding rectangle from `FlintRender::dirty`. Empty rectangles skip painting. The sum of areas can exceed the number of pixels that changed color. |
| `rates.dirty_percent`, `rates.update_dirty_percent`, `metrics.max_update_pixels` | Average percentage of the screen over all steps and after the first step, including empty updates. The maximum area in pixels excludes the first frame. For a single frame the second percentage is `null` and the maximum is 0. |
| `scene_ops`, `max_scene_ops`, `paint_ops` | Total and peak primitive counts across scenes. The last counter includes only primitives intersecting the paint clip, including the background. |
| `logic_count`, `lua_used_bytes`, `lua_peak_bytes` | Calls to `Runtime::tick` for the active Lua VM, current and peak bytes tracked by its allocator. A tick can dispatch multiple handlers. |
| `runtime_resident_bytes`, `runtime_native_heap_estimate`, `runtime_native_peak_estimate` | Host Runtime size and estimated current and peak native heap in bytes. Estimates exclude fragmentation and stack. |
| `resource_read_count`, `resource_read_bytes`, `resource_read_errors` | Core resource read counters. The top-level `pixel_hash` covers the final RGB565 frame. |

`rates.simulated_paints_per_second` divides paints by virtual duration.
`--host-timings` adds variable `host_timings` totals and maxima in
microseconds for scene construction, paint and logic (including native
calls). `hardware_measured` is always `false`. Actual FPS, dropped frames,
display transfer time, internal RAM and PSRAM require device measurements.
These Core counters do not expose allocation counts or isolated interpreter time.

`profile-diff` accepts two reports up to 16 KiB each with matching
`simulation` settings (contract revision, pointer size, screen, steps, input,
start time and locale). Use the same host build. In the `ignite.ui-profile-diff.v1`
JSON response, `delta` gives the second run minus the first, with changes
in percentages expressed in percentage points. Host timings are excluded.
`pixel_hash_changed` compares final hashes. A static scene sampled at least
twice should give `paint_count = 1` and `update_dirty_percent = 0` even
when Lua keeps running.

## One source, pinned consumers

OS and Flare mount this repository at `platform/` using Git submodules. Each parent
records an immutable SDK commit. There is no copy/export/sync tool.

```sh
git clone --recurse-submodules <consumer-repository>
git submodule update --init --recursive
```

Implement shared changes in this repository, test and push them, then advance the
submodule pointer in each consumer. Review and commit that pointer with any adapter
changes. Do not follow a moving branch automatically. Matching source commits avoid
implementation drift; development contract/build/capability checks still apply.

Host consumers may use `add_subdirectory(platform)` and `Flint::Platform`, or install
and use `find_package(FlintPlatform 1.0 EXACT CONFIG REQUIRED)`. ESP-IDF compiles the
same source release through its component adapter, not a host static library.
Board configuration, transport and display adapters remain in OS; Qt UI stays in
Flare. Factory packages/examples currently belong to this shared contract release.

## Remaining work

Recheck resource, latency and failure recovery measurements for other boards or
new native bindings. Instruction quotas do not establish a wall-clock deadline for
C code, parsing, garbage collection or filesystem recovery. Private state, input
delivery and bounded services are implemented in Application API 1 below. Physical
input/power adapters, styles and Studio editing require separate integration.
Marketplace signatures and publication remain separate work.

## Application API 1: input, state and services

`"app_api": 1` adds mandatory capability `128` (`CapAppApi`) to a Lua component's requirements. Lua still requires bit `64`; `capabilities: 65` plus `app_api: 1` therefore compiles to `193`. Older runtimes reject the missing capability. Current revision `0x20261115` requires FLM3/FLIM v2 and rebuilding all packages and consumers. No legacy decoder is provided; see [FLIM](FLIM.md). C++ ABI compatibility is not preserved.

New functions require `CapAppApi`. Invalid argument counts/types, ranges and UTF-8 terminate the handler with a diagnostic. Service/access failures return numeric `flint::Error` codes: 0=ok, 4=not_supported, 5=permission_denied, 7=source_unavailable, 9=quota_exceeded; see `include/flint/contracts.h` for the complete enumeration. No standard libraries or unrestricted `require`, `debug`, `io`, `os` are exposed.

### Events and lifecycle

The returned application table must still contain `update(dt_ms, pressed)`. An optional `event(kind, value)` handles `press`, `release`, `hold`, `rotate`, `focus_lost`, `focus_gained`, `timer`, `time_changed`, `preferences_changed`, `suspend`, `resume`. Values are signed i32; timer values are IDs 1..8, `time_changed`, `preferences_changed`, `suspend` and `resume` use 0. Callbacks run synchronously in the Core loop. There is no destroy callback: persist important state in advance. These focused input events belong to the foreground VM; background services have a separate lifecycle and no input API.

The OS adapter calls `Core::postInput({kind, value, runtime.generation()})`. An active Lua app and an empty-scope `input.focused` declaration are required. The queue holds 16 events; overflow returns quota_exceeded and mismatched generations return stale_handle. Input after focus_lost is discarded until focus_gained. Old-run events never cross a restart; suspend/stop clear the queue. Legacy packages receive presses through `update(0, true)`. OS owns physical input recognition/debounce; Flare owns QML presentation.

### Scheduling and timers

- `ignite.schedule(interval_ms)` returns an error code. Values 1..86400000 set the update interval; 0 disables periodic updates. The initial `update(0, false)` still runs. Default interval is 33 ms; scheduler dt is capped at 100 ms.
- `ignite.timer(id, delay_ms, repeating)` returns an error code. Eight slots, IDs 1..8, delay 1..86400000 ms, boolean third argument. Reusing an ID replaces it; delay=0 cancels it. Delivery is `event('timer', id)`.
- Both require empty-scope `time.timer.create`. Timers belong to the current run, are not delivered during suspension, are cancelled on resume, and are destroyed on stop/restart. The resume event can rearm them. Missed repeating periods coalesce to one delivery per tick, with no catch-up loop.

In the factory Launcher, `Core::frameAcknowledgementPending()` indicates that
the user app card, confirmation or result needs its first displayed frame.
On the Core owner thread, call `Core::notifyFramePresented(scene)` with that
exact scene after successful display, including panel activation. Rendering or
calling `paint()` alone leaves the controls locked. Core retains no scene reference.
On any display failure, including a later frame, call `Core::notifyFrameFailed()`
before forwarding input. This dismisses the card and cancels pending launcher
actions. Use the same monotonic millisecond clock for input and Core. Each
action requires a new press strictly after acknowledgment.

`Core::nextWake()` returns an absolute monotonic millisecond deadline accounting for input, timers, updates, minute changes and metric expiry; UINT64_MAX means no deadline. Adapters must call tick by that deadline and wake on external events. All callbacks in one Runtime tick share the declared instruction allowance, in addition to queue/timer bounds. At most 32 service calls are allowed per handler/Runtime tick; excess calls return quota_exceeded. This is not a wall-clock guarantee: native calls, filesystem operations, parsing and GC require hardware measurements.

An adapter can call `Core::nextWake(flint::DisplayState::off)` after confirming panel shutdown. For an idle declarative watch face in the clock role, Core then skips its minute redraw deadline, or the second deadline on the stock face with seconds enabled. Lua faces, input, transitions, the chooser, apps, alarms and background work keep their normal deadlines. Without an RTC, Core still schedules a separate time checkpoint. Use `Core::nextWake()` during dimming and recovery. Its argument defaults to `DisplayState::active`. Rebuild C++ adapters when adopting the new signature. On wake, request a full frame with `Core::scene()` even if `tick()` reports no change. The frame uses the current time.

### Services and private state

`ignite.read(service [, key])` returns `value, error`, or nil/error. Implemented names only:

- `time.read`: Unix seconds, source_unavailable before clock synchronization.
- `time.monotonic`: monotonic milliseconds.
- `system.info`: key profile (also the default) or build_id.
- `system.power.status`: passes the key to the read-only `Platform::power` adapter; absent adapter means not_supported. Device profiles define supported fields; SDK supplies no fake measurements.
- `system.locale.read`, `system.theme.read`, `system.settings.read`: string by key from active locale/theme/system settings; missing key means source_unavailable.

To distinguish approximate time after a restart from manual adjustments, RTC readings or Companion sync,
a UI component can read `ignite.read('system.settings.read', 'time_source')`.
A successful read also subscribes the active component to `event('time_changed', 0)`.

A successful foreground read of `system.settings.read` / `power_profile` subscribes to profile changes.
An authorized read of `system.locale.read` / `language_code` subscribes to changes in the code
and its availability, even when the current locale lacks the key. Core coalesces changes
to subscribed keys into one `event('preferences_changed', 0)` per tick.
Read the current values in the handler and again on resume.
See the [Lua reference](LUA-API.md) for timing and permissions.

Each requires its same-named empty-scope declaration. Runtime checks capability, active/initializing state and the canonical permission class before calling Core. The listed reads check component declarations; narrow outputs additionally use current Core authorization, including session ui.brightness. Registry entries do not expose arbitrary services. Unknown names return not_supported. Registry membership does not implement a service. App-supplied principals/grants are never accepted.

- `ignite.storage_get(key)` returns string/error or nil/error.
- `ignite.storage_get(key, default_integer)` parses saved i32 text; missing key or implementation returns the default and corresponding error. Invalid numeric contents return nil/invalid_argument; corrupted storage is not hidden by defaults.
- `ignite.storage_set(key, string_or_integer)` and `ignite.storage_delete(key)` return an error code. Integers are i32; values are stored as UTF-8 or decimal text.

These require empty-scope storage.private. Keys: 1..32 `[a-z0-9_]` characters; strings: at most 192 UTF-8 bytes, no NUL. Each package has at most 16 keys and a 4096-byte file. Core derives the namespace from the active manifest. `app-<package-id>.kv` stores a version, package ID, claimed publisher, pairs and CRC-32; publisher claims and CRC do not authenticate identity. Existing writeAtomic replaces the file; failed writes retain the previous file. At most one successful write per second per Core instance, including application switches; process restart resets the throttle. Apps should coalesce changes and handle quota_exceeded. Same-ID/publisher updates and rollback retain data; uninstall deletes it. Apps migrate their own schemas. This is not encrypted/secure storage, backup or shared filesystem access. Physical power-loss durability depends on the filesystem adapter and has not been verified here.

### UI and diagnostics

`ignite.value(key, value)` additionally accepts UTF-8 strings up to 192 bytes. There are at most 16 published keys, with existing aggregate text/scene limits. `${app.key}` only reads app-published data; strings are not reinterpreted as templates.

`ignite.set(node, property, integer)` adds color (RGB565, 0..65535), visible (0/1), and image for image nodes. The first/background node stays immutable. image returns an error code and accepts only a package-owned FLIM section after ui.resources, format, dimension and length checks; it updates node dimensions from the image. Other successful set operations return no values. Source JSON nodes may have unique IDs matching `[a-z][a-z0-9_]*`, at most 32 characters. The compiler creates a lexical `ui` table, e.g. `ignite.set(ui.indicator, 'visible', 0)`. Names count toward the 16 KiB Lua source limit; the binary scene format and node numbering are unchanged.

`ignite.log(text)` accepts up to 128 UTF-8 bytes and returns an error code. The first eight records per run are retained; further writes return quota_exceeded. Apps gain no stdout/filesystem access. `Runtime::diagnostic()` retains error, load/update/event phase, Lua message with source line, used/peak memory, consumed instructions and logs after VM teardown. Core retains the bounded last-failure report across recovery and exposes it through authenticated Companion diagnostics. Messages are limited to 160 bytes, logs to 8×128; no native pointers or debug interface are exposed.

### Reproducible scenarios

```sh
python3 tools/ignite.py build examples/counter/project.json build/counter.ignit --validator build/docs-sdk/ignite-check
python3 tools/ignite.py run build/counter.ignit --scenario examples/counter/scenario.json --runner build/docs-sdk/ignite-run --image build/counter.ppm
```

run uses shared Core and a virtual monotonic clock. JSON contains exactly steps (1..4096 entries, file at most 256 KiB). Operations: advance with ms 0..86400000; input with kind and optional value/expect (expected enqueue error); suspend, resume, restart (new application run), reboot (new Core with retained storage); expect_text, expect_state, expect_error (Core's last logic error); permission with permission/scope/enabled via the trusted Companion API. Revocation applies to implemented grant permissions, not automatic permissions. Unknown fields/operations and wrong types are rejected. The first failed assertion exits with a nonzero status and step number. `--factory` supplies factory packages for recovery tests.

In `--scenario` runs, `advance` moves the virtual clock used by timers. The CLI measures [background service budgets](BACKGROUND-SERVICES.md) separately using the current thread’s CPU time. On Linux and macOS this requires a working `CLOCK_THREAD_CPUTIME_ID` with a resolution of 1 µs or finer. Waiting and preemption then consume no budget. If the startup probe fails or the clock is unavailable, including on Windows, the runner keeps using `steady_clock`, which counts pauses. A subsequent CPU clock read failure stops the scenario. Service limits, profiling, Flare and firmware are unchanged.

An `expect_service` mismatch reports the package and component, expected `state` and `reason`, actual values and the service error code `status`. An unspecified reason appears as `reason=any`. For example, `actual state=4 reason=7 status=15` means the service faulted after exceeding its execution limit. A missing component is reported as `service not found`.

With `--storage DIR`, the simulator saves state across runs in `DIR/.ignite-simulator`. When calling `ignite-run` directly, pass `DIR` as the first argument after `--scenario`. Files in `DIR` stay in place. Start with fresh state when switching from the previous layout. Without `--storage`, the CLI uses temporary storage.

The simulator creates a private directory with a `.owner` marker. It rejects an existing directory with a missing or invalid marker, unexpected filenames, links, or concurrent use. On POSIX, only the owner may access the state directory. Use a trusted parent directory and prevent external changes during a run.

Scenarios do not verify display/input drivers, physical BLE, Flash durability, device RAM/stack, latency or battery life.

## Memory budgets and launch

`Platform::memory` defines stable package admissibility. Do not populate it with current free heap: temporary memory pressure must not hide an installed package or trigger rollback. Optional `available_memory` is checked by Runtime at launch only, separately for internal RAM and PSRAM. Failure returns `resource_exhausted`, preserving the catalog and the previous app until ownership transfer. A verified installed update is not rolled back solely because activation runs out of memory; Core attempts the factory clock and records the launch error.

The foreground Lua heap cannot exceed `declared internal - 16 KiB`. The declaration additionally reserves estimated native manifest/component allocations, `LuaApp::Impl` (including published values), and Lua source at the loading peak. The Lua heap is reduced when necessary; its 16 KiB minimum remains. An older package whose actual native peak exceeds its declaration may now fail launch; package format and ContractRevision remain unchanged. Impl allocation failure is explicit, and failed launch releases the file and resources even before lifecycle.create.

Diagnostics distinguish `runtime_resident_bytes` (fixed Runtime, including ResourceManager and its buffers, already included in the platform baseline), native heap/peak estimates, and Lua used/peak. STL capacity estimates exclude allocator headers, fragmentation, stack, validation/scene bindings and hardware queues. The adapter must measure the full peak and largest free block; estimates do not guarantee total RAM.

## Touch and interactive system screens

On Spark, Core reserves the bottom 28 px of an app for Home. The built-in Apps list reserves only the bottom 8 px. Start there and release at least 48 px higher, with upward travel at least 1.5 times the horizontal displacement. This returns to the selected watchface, even from an app without touch handlers. A tap in this band can deliver down and up in the same tick. Start a scroll above the band. Watchfaces, boot and protected system prompts retain their own input handling.

Touch packages declare `app_api: 1`, `CapTouchEvents=2048` and `CapInteractiveUi=4096` alongside Lua/Declarative/AppApi (6337 combined). These are Runtime API capabilities, not a claim that the device has a physical touch sensor. Input requires `input.focused`, navigation `ui.navigation`, and catalogue access `packages.list`.

`InputEvent` retains its leading `kind/value/generation` fields and adds logical `x/y`, `pointer` (0..15) and monotonic-ms `at`. New kinds are `touch_down`, `touch_move`, `touch_up`, `touch_cancel`. Coordinates are bounded to −320..640 for movement outside the viewport; stale generations are rejected. Consecutive moves for one pointer are coalesced, without replacing down/up/cancel. Lua receives logical coordinates, pointer ID and monotonic milliseconds through `event(kind, value, x, y, pointer, at)`.

If a component depends on grouped touch samples, declare `CapTouchBounds` (65536) in its capabilities together with Lua, `app_api: 1`, `CapTouchEvents` and the unscoped `input.focused` permission. World Clock v4 requests 71875 including its other capabilities. A host without the bit returns `not_supported` before installation or launch. Update the firmware before retrying. C++ callers create a `MoveBounds` from a single sample and merge additional samples with `include` to preserve both axes and diagonals.

For `touch_move` and `touch_up` the next four arguments, `minX, minY, maxX, maxY`, give the inclusive bounds of samples delivered together. The final sample supplies `x, y, at`. Processing the queue, switching pointers or receiving another event kind ends a move group. A tap in the Home band can defer short moves until release, so check the bounds on release too.

The final four arguments are `minSum, minDiff, maxSum, maxDiff`. These are the minimum and maximum of `x+y` and `x-y` over those same samples. To enforce an 8 px Manhattan tolerance from a press at `(a,b)`, check that both sum bounds are within 8 of `a+b` and both difference bounds are within 8 of `a-b`. Checking the rectangular corners alone can overestimate travel when the farthest X and Y occurred at separate times.

For a rectangular button, cancel the press if either opposite corner of the reported bounds lies outside the button. Keep it cancelled until the next press. The bounds cover reported samples only. See the [World Clock handler](../../examples/world-clock/main.lua).

- `ignite.read('packages.list', 'count')` returns the app count and error. `revision` detects catalogue changes.
- `ignite.catalog(index)` returns `name, target, error`, with zero-based indices matching catalogue icons. Names fit the 164 px label in each row. Targets are validated `package/component` strings.
- `ignite.action('role', 'clock'|'launcher'|'settings')` and `ignite.action('launch', target)` return an error and queue navigation after Lua returns. A focused release/up callback is required; load/update/timer calls return `user_interaction_required`. Deferred actions are generation-bound.
- `ignite.action('system', command)` additionally requires a factory package with the active Settings role. Commands are `ble_toggle`, `offset_up`, `offset_down`, `language`, `screen_timeout`, `seconds`, `motion`, `power:<profile>`, `hour_format`, `date_format`, `week_start`. Claiming Settings metadata does not grant a user package this authority.

Host compilation supports `components[].logic.includes`: at most eight relative UTF-8 Lua sources within the project root, concatenated before `components[].logic.path`. The original 16 KiB source bound includes generated UI IDs. Runtime gains neither `require` nor filesystem access. Base Lua screens declare 48 KiB internal memory and 4096 instructions; platform limits are unchanged.

Time and calendar preferences use strings. The values in each row are in the order used by the factory Settings action. The first value is the default.

| Key and action | Values | Effect |
| --- | --- | --- |
| `hour_format` | `24`, `12` | The stock clock uses 24-hour time or 12-hour time with an AM/PM indicator. |
| `date_format` | `dmy`, `mdy`, `ymd` | The stock clock shows DD.MM.YYYY, MM/DD/YYYY or YYYY-MM-DD. |
| `week_start` | `monday`, `sunday` | First weekday for calendar views. |

Companion clients read and write these keys with `settings_get` and `settings_set`. Apps declaring `system.settings.read` can use `ignite.read('system.settings.read', key)`. Unknown values return `invalid_argument`. A failed settings write preserves the previous preferences.

Rebuild Core and the factory `system.clock` package together. The stock clock and its chooser preview apply the UTC offset before formatting. Power profiles can hide seconds while retaining the chosen hour and date format. Other watch faces receive HH:MM and DD.MM.YYYY from `${time.read}` and `${time.date}` and can use the preferences for their own layout.

In [factory Settings](UI-LAYOUT.md), the `screen_timeout` action selects the next idle interval. In an authenticated, compatible session, `settings_get` returns `screen_timeout_s` and `settings_set` accepts only the strings `5`, `10`, `15`, `30` or `60` for that key. Other values return `invalid_argument`. A failed write (`io_error`) preserves the previous interval and all other settings. If the key is missing or invalid at startup, Core uses 15 seconds.

The OS adapter calls `unsigned Core::screenTimeoutSeconds() const` on the Core owner thread after `begin()`. It reads the current interval from memory. On the same thread, `bool Core::reducedMotion() const` combines the personal `reduce_motion=1` preference with the active power profile. The OS tracks inactivity and controls the display.

Persistent `show_seconds` and `reduce_motion` accept `0` or `1` via `settings_get/settings_set`. Both default to `0`. Seconds apply to the built-in clock. Reduced motion opens Apps on release without a sliding panel, disables scroll inertia and overscroll, and shows the boot mark immediately. Flare Preview and physical controllers need corresponding event adapters; SDK host tests inject events directly through Core.

### Power profiles

Read `power_profile` with `settings_get` on an authenticated, compatible connection. Send one of the five values below with `settings_set`. Core defaults to `balanced` if the stored value is missing or invalid, without writing to flash. An unknown value returns `invalid_argument` on write. A storage failure leaves the previous profile active.

| Value | Behavior |
|---|---|
| `balanced` | Use the standard behavior and personal preferences. |
| `performance` | Request menu transition and scroll frames every 16 ms and splash frames every 20 ms. The user's reduced motion preference takes precedence. |
| `economy` | Cap brightness at 40%. |
| `watch_only` | Cap brightness at 20%. Keep the built-in clock, Settings and system alerts. Block normal app launches and watch face selection. Open Quick settings and tap **Exit** to leave this mode. |
| `night` | Cap brightness at 10%. New app sound requests return `source_unavailable`. A tone already playing can last up to five seconds. The system alarm and timer respect global mute. |

The last three profiles disable system animations and seconds on the built-in clock and pause [background services](BACKGROUND-SERVICES.md). The brightness ceiling applies to automatic brightness and temporary app requests. During a drag, Quick settings shows your selection. After release it shows the acknowledged level. Switching profiles preserves personal preferences and leaves Bluetooth unchanged.

The [factory Settings page](UI-LAYOUT.md) sends one command per selection, such as `ignite.action('system', 'power:night')`. With `system.settings.read`, apps can use `ignite.read` for the `power_profile` string and numeric `motion_reduced` (0 or 1 including profile limits). The `reduce_motion` and `show_seconds` keys report personal preferences. Rebuild Core and the factory packages together.

## Application icons

See [FLIM.md](FLIM.md) for FLIM v2, FLM3 manifest resources, theme selection, converter commands and bounded memory. Example: `examples/icons/project.json`. `ignite.catalog(index)` returns `name, target, error`; the placeholder symbol is removed. `catalog_icon` nodes support `ignite.set(node, "catalog", index)`. All consumers and packages require revision `0x20261115`.

The [stock set](UI-LAYOUT.md) provides INDEX8 colour icons and separate A4 masks
for the system sections and four example apps. System package PNGs live in
[system/assets/](../../system/assets/). Edit the SVGs in the repository and
export both versions at 48×48. The `python tools/build_system_icons.py` command
draws alternative Clock, Settings and Services designs in
`build/generated/system-icons/`. To check the stock artwork, rebuild the
packages with `python tools/build_system.py`.

Read-only numeric `utc_offset_minutes` under `system.settings.read` provides a typed UTC value; the original string `utc_offset` remains available.

## Generation without source-tree writes

Pillow is required for factory package generation during CMake configure, including builds with tests disabled.

CMake automatically runs `cmake/FlintGenerate.cmake`. Outputs live in `<build>/generated/include/flint/`, `<build>/generated/factory/` and `<build>/generated/examples/<name>/sample.ignit`. The library searches generated headers before source headers, and SDK installation exports the generated versions. Tests receive `FLINT_FACTORY_DIR` and `FLINT_EXAMPLES_DIR` and do not rely on checked-in binary packages.

Direct `generate_registry.py` defaults to `build/generated/include`; `build_system.py` defaults to `build/generated/factory` and `build/generated/examples`. Independent builds must select their own output directories:

```sh
python3 -B tools/generate_registry.py --output build/generated/include
python3 -B tools/build_system.py --output build/generated/factory --examples-output build/generated/examples
# Firmware: compile only factory packages.
python3 -B tools/build_system.py --output build/firmware-factory --skip-examples
```

Unchanged outputs retain their timestamps. Changed files publish through individual atomic replacements; an input compilation failure leaves previous packages untouched. The entire package set is not an atomic transaction: consumers must wait for successful generator completion. One build owns each output directory; do not point it at source `factory/`, `examples/` or `include/`.

`build_system_icons.py --output <dir>` and `build_builtin_fonts.py --font-dir <fonts> --output <dir>` also default to `build/generated/`. Updating maintained PNG/font sources requires a separate reviewed copy, never an implicit build side effect.

Current touch/UI contracts use `ContractRevision=0x20261115` with nominal Application API 1. Consume the matching SDK tree as a whole: headers, `core_ui.cpp`, `core_touch.cpp`, assets and system packages. Equal nominal API versions do not make older revisions compatible. OS and Flare use the factory packages generated in their respective build directories.


[Background services, FLM3 component budgets, IPC and atomic shared state](BACKGROUND-SERVICES.md).

## Factory

The factory sources live in `system/`. CMake calls `tools/build_system.py`
through `cmake/FlintGenerate.cmake`. Each `system/*.json` project produces
a matching `.ignit` file. FlinT OS packs these files into a LittleFS image
and Flare embeds them in Qt resources. For manual simulator runs replace
the old `factory/` path with a build output such as `build/generated/factory`.

Finish both independent builds. Check the full `platform` submodule SHAs
and the actual `FLINT_PLATFORM_DIR` paths in both `CMakeCache.txt` files.
For a coordinated release use the same SDK commit for both products and
the tool. Different commits can produce different packages even when the
contract revision matches.

From the SDK source checkout with Python 3.11+, pass the two package directories in
OS, Flare order. This example assumes sibling repositories.

```sh
python3 -B tools/compare_factory.py \
  ../flint_os/build/verified-spark/generated/sdk/factory \
  ../flint_flare/build/flare-contracts/platform/generated/factory
```

The tool reads files without modifying them. It checks names against
`system/*.json`, checks the header, file length, contract revision and embedded
SHA-256, then compares bytes. It rejects invalid section counts, index offsets,
nonzero reserved flags and index tables that extend past the end of the file.
The checksum also catches identical damage in both copies.
The report sorts filenames and shows whole-file SHA-256
digests. Linked packages and files shared between builds are errors.

Exit code `0` means a match, `1` indicates a catalog, integrity or content
error, and `2` indicates invalid arguments or input directories. To check
provenance, compare each build separately with fresh output from its SDK
pin. The comparison covers files before image or resource packaging. Use
`ignite check` for full format and compatibility checks.

### Checking an SDK revision in Spark and Flare

[Spark consumer builds](../../.github/workflows/spark-consumers.yml) runs
for `spark-v*` and `v*` tags, on manual dispatch in Actions and for pull
requests that change the workflow or the comparison tool. To check a candidate
before tagging, run it on the SDK branch. The Ignite SDK workflow tests the SDK itself.

Two jobs build the ESP32-S3 firmware and Linux Flare independently from their
respective `main` branches with the same SDK revision via `FLINT_PLATFORM_DIR`.
The Flare job validates each factory package with `ignite-check` and runs
the test suite. Once the factory files match byte for byte, the Actions
summary shows the tested commits, current `platform` pins and proposed changes.

The workflow has read access only. Open a separate pull request for each pin
that needs updating and wait for product checks. Hardware testing and Flare
builds for Windows and macOS run separately.
