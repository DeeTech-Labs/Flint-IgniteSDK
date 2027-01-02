[Русский оригинал](../ru/ARCHITECTURE.md)

# Flint IgniteSDK

The shared C++20 platform used by FlinT OS, Flare Preview and the local simulator. Public OS API, Face SDK, Ignite format and Companion protocol versions remain **1**. Development contract revision and build identity are checked separately; incompatible binaries must never be accepted merely because both report v1.

This repository is the single source of the portable runtime, package contracts,
compiler, SDK tools and tests. [FlinT OS](https://github.com/DeeTech-Labs/FlinT-OS)
and [Flint Flare](https://github.com/DeeTech-Labs/Flint-Flare) consume pinned commits
as Git submodules at `platform/`. See [SDK.md](SDK.md) for standalone installation,
Lua programming and consumer updates. No generated source copies are maintained.

## Architecture

The ESP-IDF layer owns hardware, native USB, authenticated NimBLE, mounting and recovery. Portable Core owns package transactions, consent, time, component selection, event scheduling and application lifecycle. Runtime reads compiled UI and individual resources through indexed file access. Factory packages and user packages use the same manifest, validator and Runtime. Core selects factory components by role metadata; it contains no built-in watchface layouts or application-name switch statements.

Flare preserves its QML shell, visual theme, icons, fonts, effects and localization. Its service layer consists of PlatformClient (device/transport lifecycle), IgniteHub (packages and consent), Studio (project compilation), Preview (shared renderer) and CompanionService (host policy and metrics). Its simulator runs the exact same portable Core through binary framed requests, in a disposable directory, without opening a device.

API and permission registries are generated from `spec/services.json` and `spec/permissions.json`. Services that are not implemented return `not_supported`. Listing a future permission does not advertise a working hardware or host integration.

## Ignite container

Integers are little endian, except compiled UI scenes, whose codec explicitly uses big endian. Never cast wire bytes to native C++ structs.

The 64-byte container header contains: magic `FLIGNIT\0` at 0; u16 format version at 8; u16 header size at 10; u32 development revision at 12; u32 total length at 16; u32 entry count at 20; u32 index offset at 24; u32 reserved zero at 28; SHA-256 at 32. The hash covers the entire file with the digest field zeroed.

Index entries are 24 bytes: u32 ID, u16 section type, u16 codec, u32 offset, u32 length, u32 flags, u32 reserved. IDs increase strictly, sections do not overlap and the final section ends at EOF. Exactly one section is a manifest. Supported sections are manifest=1, component=2, resource=3, UI=4, Lua=5, locale=6, signature=7. Codec, flags and reserved must be zero. Package size is bounded to 1 MiB, section count to 1024 and manifest size to 4096 bytes. These are parser/security limits, not fixed installation slots.

The manifest starts with `FLM3`, followed by u16-length UTF-8 ID/name/publisher, u32 package version and u16 component count. Each record contains component ID, type:u16, role:u8, section:u32, logicSection:u32, three budget:u32 values, capabilities:u64, permission count:u16 and permission/scope pairs. Four u32 main/mask/light/dark icon IDs follow components (0 means absent). Limits are 32 components and 64 distinct permission/scope pairs in the package union. Services have section=0 and a separate Lua section, without UI/input declarations; at most one service per package. Runtime checks each caller component budget/declaration rather than inheriting the union. FLM2 is rejected; envelope version remains 1.

Compiled UI supports rectangles, rounded rectangles, lines, text, small masks and indexed RGB565 images. Text bindings expose only declared APIs. Own resource access requires `ui.resources`. Fonts use indexed FLGF glyph atlases with bounded scratch storage; images use [FLIM v2](FLIM.md): A4, INDEX8 RGB565/A8 and RGB565+A8. The compiler performs TTF/PNG conversion on the computer. Nothing on the watch parses TTF, SVG, YAML or source JSON.

The scene description and built-in rasterizer/font algorithms were retained as portable graphics primitives. The old FaceRegistry, fixed layouts, IgnitDefinition, three-slot manager, textual installer and command parser were removed.

The resource cache holds 32 views with round-robin eviction: a full cache does not limit accessible sections. FLIM reads cover only the intersection of the image, screen and `Canvas::clip`. FLGF metrics and bitmaps are read separately; the metrics cache holds 16 glyphs and resets on package rebinding. Runtime stores derived resource-text bounds in the in-memory `Op::ink*` fields. These fields are not serialized; decoded scenes without derived bounds retain conservative full-screen invalidation.

Runtime parses `${...}` at launch: an unclosed substitution returns `invalid_package`, and more than 32 substitutions in an operation returns `execution_limit`. The fixed substitution-end table uses 1024 bytes; text assembly uses bounded buffers without copying `Values`. The 192-byte limit for one text operation applies to its final substituted output. Lua updates keep the same frequency, but unchanged properties and published values do not request repaint. Core reuses bindings between changes to time, settings, catalog and external data. Catalog traversal caches up to 32 factory IDs per visit; larger factory catalogs fall back to scanning to preserve factory identity protection.

`PackageManager::revision()` invalidates catalog caches after `begin()` and successful commit/remove/rollback. The launcher reuses five rows while scrolling through the catalog. It retains no full manifests. Metrics identity is cached per Runtime generation and catalog revision and checked against the loaded package; declarations, capabilities, application state and live grants are checked on every access. Files changed outside PackageManager require reinitialization through `begin()` and restarting the affected application. SHA-256 still does not authenticate publishers.

Nominal versions and Companion framing are retained; ContractRevision is now 0x20261115, manifests use FLM3, images use FLIM v2 and scenes support CatalogIcon. Rebuild all packages. C++ object sizes (including `Op`, `Runtime`, `Core`) changed, and `Values` now uses a transparent comparator (`std::less<>`); rebuild SDK and consumers of its headers together. Custom renderer integrations should set `resourceMetrics` alongside `resourceGlyph` to avoid reading bitmaps during measurement. The added caches are bounded; memory capacity and latency on a specific board still require separate validation.

## Storage and recovery

`Platform::read_only_factory` defaults to false. Enable it only if the factory
volume stays immutable throughout the Core's lifetime and all user catalog
mutations go through its PackageManager. A successful factory scan records
IDs, filenames and roles in directory order, up to the same 32 entries used
for factory ID protection. Each lookup reconstructs the path from the mounted
directory. Launch reopens and validates the selected package and checks current
memory. A larger catalog retains ordered search on a miss and requires a factory
scan for service queries.

A successful full catalog walk records the number of service components for
that revision. Requests past the end return immediately. Only a complete index
with no factory services can skip that part of the walk, and its IDs still
take precedence over user packages. Service state and permissions stay live.
A change to this C++ adapter API requires rebuilding consumers. The on-device
package and Companion wire formats are unchanged.


Factory packages are read-only filesystem contents built with the firmware. User packages are immutable objects named by their container digest. Each user package has an atomic `.ref` and a previous-version reference. Installation uses `incoming.part`, durable block writes, a complete-file transfer digest, container/manifest/UI validation, then an atomic reference commit. Repeating a block is allowed only when its existing bytes match. Reopening the same transfer resumes at its durable offset.

When a different upload replaces a partial one, Core prepares empty staging data and new metadata before renaming the previous pair to `incoming.part.old` and `incoming.part.meta.old`. It publishes the empty file first. Publishing `incoming.part.meta` commits the replacement. On startup or the next `install_begin`, Core restores the previous pair if publication was interrupted, or removes its backups if publication succeeded. The previous payload is never copied.

Core retires the rollback marker `incoming.part.meta.old` before deleting the old payload. Cancelling the new upload cannot reactivate the old one if payload cleanup fails. Resume, chunk writes and commit require a canonical decimal size and a 64-character lowercase hexadecimal digest. A read failure or short read returns `io_error` and preserves the received bytes. If the record is readable but malformed, chunk writes and commit return `invalid_state`. A valid `install_begin` replaces the damaged pair using the same transaction and starts at offset zero.

Replacing `<id>.ref` atomically selects both the installed version and its rollback target. For example, if version 2 can roll back to 1, a failed or interrupted update to 3 keeps that option until the switch. After the switch, version 3 can roll back to 2. This holds immediately and after restart.

Core stages the name of the current object in `<candidate-digest>.r.tmp` before moving the candidate. Only the digest selected by `.ref` makes that file authoritative. Core then renames it to `<id>.ref.previous`. If the rename is interrupted, rollback and garbage collection use the selected file directly and startup retries the rename. Keep these files in place when restarting a simulator scenario with `--storage`. Existing installations need no migration.

Startup restores a valid previous version if the current reference is malformed, the object is missing, or validation confirms corruption. Read errors and insufficient memory for the current version (for example, a boot without PSRAM) preserve both versions. Failed active updates reload the previous version. User operations cannot replace or remove factory identities.

Core commits package removal by renaming `<id>.ref` to `<id>.removing`. Until then, selected roles, service autostart, permissions and running instances are unchanged. After the rename, an I/O error can mean that removal has committed and cleanup is incomplete. The marker blocks reinstallation. On startup Core retries cleanup against the current settings and permissions, retaining other packages’ choices. It deletes the marker only after saving those changes and removing private and shared data and the previous reference. If recovery fails, startup reports the error and keeps the marker for the next attempt.

Core supplies the optional cleanup callbacks to `PackageManager::remove` (after the rename) and `PackageManager::begin` (once per pending removal). Low-level callers that supply their own cleanup must make it safe to repeat. A callback error leaves the marker in place. Rebuild C++ consumers with the updated header. The on-disk format is unchanged.

During startup and package removal, the SDK collects unreferenced digest-named objects only after a complete directory scan and successful reference reads. If a `.ref` or an existing `.ref.previous` cannot be read, object cleanup waits for the next successful scan. Startup also removes interrupted atomic-write temporaries and retains the current transfer for resume. The production catalog visits one manifest at a time instead of retaining every inactive manifest in RAM.

During installation, a read error on the current version or its reference stops the operation with `io_error` before publication. Reinstallation can still repair a missing or demonstrably corrupt package. If the current version exceeds the available memory but its manifest passes validation, the SDK still requires the same declared publisher and a higher version number. The new version must fit the available budget.

Recovery remains outside user packages. Flare can restore factory role selections. The firmware can show its own recovery screen and process USB independently of the active Ignite. NVS trust keys and non-erased corrupt filesystems are never automatically wiped.

## Security

A/P/S/U/X/R grants bind application, claimed publisher, installed content generation, exact scope, expiry, session or explicit action. Automatic access still requires a manifest declaration. Restricted rights are unavailable to ordinary user packages. Session consent ends on disconnect; upgrades do not inherit expanded or earlier-version consent. Revocation invalidates samples and queued events.

CPU/RAM are available only with an active matching `companion.pc.metrics` grant scoped to `cpu,ram`, and the independent Flare policy enabled. Samples received without watch consent are rejected. Samples expire after ten seconds, and switching apps clears them. The host collector currently supports Linux; unsupported collectors do not fabricate measurements.

SHA-256 verifies integrity, not publisher authenticity. User publisher strings are never treated as signatures or privileged identity. Factory trust comes from the protected firmware-provisioned volume. No user package has access to QProcess, arbitrary shell commands, raw GPIO, another app's memory or transport internals.

BLE commands require encryption, authentication and bonding. Numeric comparison is authorized through the retained local USB channel; BLE cannot open or approve its own pairing window. USB and BLE use the same framed service contract, without a textual fallback.

## Companion framing

A frame is `FLCP`, u8 version=1, u8 response flag, u16 method ID, u32 nonzero request ID, u32 payload length, payload, then CRC-32 over header and payload. Maximum payload is 4096 bytes. Readers accept fragmented frames, reject invalid checksums and discard leading noise. Responses start with a u16 Error code. Payloads use the shared explicit Writer/Reader codecs; strings carry u16 byte lengths. Service IDs are fixed by `spec/services.json` and checked against the C++ enum.

The handshake carries protocol, development revision, build ID and required capabilities. No state-changing operation is accepted before compatibility and transport trust checks. Transfer chunks are independent of ATT fragmentation. BLE uses acknowledged 20-byte GATT fragments and generation checks to discard disconnected work.

## Build and local validation

```sh
python3 -m pip install Pillow
python3 tools/generate_registry.py
python3 tools/build_system.py
cmake -S . -B build/docs-sdk -DCMAKE_BUILD_TYPE=Debug
cmake --build build/docs-sdk --config Debug
ctest --test-dir build/docs-sdk --output-on-failure -C Debug
```

Build an application without changing or flashing OS source:

```sh
python3 tools/compile_ignite.py \
    examples/pc-monitor/project.json build/pc-monitor.ignit
```

Integration tests exercise resume, duplicate chunks, integrity failures, updates, rollback, factory protection, permission checks and revocation, custom fonts/images, stale handles, repeated switching and framing. Flare's offline smoke test loads the actual QML interface and simulator. Physical device tests are excluded.

Use four spaces, no tabs, in maintained source. `.editorconfig` and `.clang-format` capture the project style. Generated font data is not manually reformatted. `tools/build_builtin_fonts.py --font-dir /path/to/lato` regenerates the common built-in font subsets.

Built-in fonts share identical masks and overlap transparent bytes at adjacent mask boundaries. Use `fontPixelOffset` to locate each mask. Offsets may repeat or appear out of order. Row stride equals the glyph width in bytes. The generator checks that every offset fits in 16 bits. Dimensions, bearings and baseline placement are preserved.

Run `python3 -B tests/test_generation.py BuiltinFontTests GenerationTests.test_font_authoring_defaults_to_output_directory` to check metrics and pixels for all four built-in fonts against their pre-packing hashes. For exact regeneration, use Lato Regular, Bold and Light matching the SHA-256 values in the corresponding `.inc` headers and compare the generated files with the checked-in assets.

## Explicit remaining limits

Lua 5.4.9 is the only application scripting engine. Its bounded prototype runs on
host builds, the shared simulator and FlinT Spark firmware. Isolated background services run in the same Core owner loop under a bounded model pool; see [lifecycle, IPC, quotas and migration](BACKGROUND-SERVICES.md). Registry entries for future permissions do not imply implemented APIs.

[FlinT Spark](https://github.com/DeeTech-Labs/FlinT-OS/blob/main/docs/en/hardware/spark.md) uses an ESP32-S3 with 16 MiB of flash and 8 MiB of octal PSRAM.
The firmware partition table uses the first 4 MiB for boot and system data,
two application slots, a factory volume and writable storage. The renderer prefers
PSRAM for the framebuffer and stages DMA rows in internal memory. Verify memory
headroom, BLE, power-loss recovery and battery life on the device.

Design sources: [full discussion](https://chatgpt.com/share/6aea633e-6744-83eb-8ef1-564b610456bb), [final summary](https://chatgpt.com/share/6aeb20f7-8fbc-83ed-8fde-b505b0d2baf9). The current Lua-only implementation supersedes earlier execution proposals.

## Standalone Ignite SDK

See [SDK.md](SDK.md) for the independent `ignite init/build/check` workflow,
installation, exported `Flint::Platform` CMake dependency, and pinned Git submodule integration. The validator uses this runtime directly; its report
does not claim measured device fit or publisher authenticity.


## Licensing and language policy

See [licensing scope](LICENSING.md). Russian is canonical; this is the English translation. Earlier license grants remain intact.

## Application API 1

This additive Lua extension requires capability 128; binary formats, protocol identifiers and ContractRevision are unchanged. Runtime owns the input queue (16), timers (8), bounded string values and diagnostics. Core implements authorized read-only services and private package storage (16 keys, 4096 bytes, atomic replacement, CRC-32, one successful write per second per Core). Callbacks in a tick share the instruction budget; service calls are capped at 32. Adapters use postInput and nextWake; hardware integration remains in consumers. C++ class sizes changed and require rebuilding consumers. Additional fixed structures and storage temporaries do not expand the Lua heap: the existing 16 KiB deduction is unchanged, but total native peaks/stack need new device measurements. See [SDK.md](SDK.md#application-api-1-input-state-and-services) for the full contract and limits. The simulator executes the same Core/Runtime with virtual-time scenarios.


## Companion Demand and diagnostics

[Companion Demand v1](COMPANION.md) separates Device Control and session-bound data
providers within one Core. Disconnecting another client does not clear metrics or
local runtime events. Consumer generations also change on suspend/resume while
input handle generations retain their existing contract.

Optional `Platform::microseconds` enables cumulative count/total/max timings for
requests, logic ticks, scenes, paint and resource reads. Resource reads/errors and
EventBus overflows are counted without extra tasks or queues. Phases may be nested.
Diagnostics do not dirty the scene. Replies fit MaxPayload and 128 fields, prioritize
Lua fault details, and mark omitted optional fields with `diagnostics_truncated=1`.
Python clients accept numeric and textual values. C++ class sizes changed: rebuild
SDK and consumers together. Wire/package ContractRevision remains unchanged.


## Resumable installation verification

Adapters use `Core::process`, `tick`, `replyReady` and `takeReply` on one owner.
`install_commit` may defer its existing reply (same method, request ID and payload)
until validation and publication complete. `Core::handle` remains the synchronous
native interface. Wire, package and `incoming.part.meta` formats stay unchanged.

Core holds one pending installation and one result slot. Index/hash verification
reads at most 4096 bytes per tick. It reads the sorted index in batches and hashes
those same bytes before continuing through the rest of the file. Full SHA-256
blocks are processed directly; only partial blocks are buffered. Lua/UI sections
are read in chunks; each step decodes at most one bounded scene. Header, manifest and reference validation have
separate fixed bounds. Runtime, input and other clients continue between steps;
catalog mutations and further upload chunks return `invalid_state`. Application
switching remains allowed; restart requirements are decided at publication.

Owner disconnect before publication cancels validation, closes files and preserves
staging/metadata for resume. Once publication starts, its four stages (proof check,
rollback staging, object move, atomic ref replacement) finish even without the
session; an undelivered reply is discarded. Reconnecting clients inspect the
catalog. Flare cancels by disconnecting, which cannot undo durable publication;
it waits up to 45 seconds and reports completion only after success.

Before publication, garbage collection handles one directory entry or one pair of
current/previous references per tick, with memory independent of catalog size.
Only unreferenced content-addressed objects are removed. Objects orphaned by this
publication are collected at the next install or startup. After checking the proof,
Core writes `grants.bin` without the updating package's grants in a separate step.
If the package has no grants, this step does not write to Flash. Until publication
finishes, Core rejects `permission_set` and excludes those grants from other grant
writes. Replacing `.ref` commits the update. Only then does Core revoke live grants
and stop the previous version's services.

An error before the reference switch preserves the previous version, its live
grants and running services. If Core already excluded the grants on disk, it
saves the current grants again. Core returns any restoration error to the client
and reports it in `install_grant_restore_error` until the next installation.
Power loss between the writes or a failed restoration may require granting
permissions again to the previous version after restart.

`PreparedInstall` binds proof to an open immutable file and PackageManager revision.
Publication checks the revision, original reference, open-file version and staging
object identity. Windows read handles deny writes and permit transfer into
content-addressed storage; POSIX also compares inode/device. Storage has one owner;
external changes must invalidate proof. LittleFS lacks complete host file IDs, so
Core/hardware adapters prohibit concurrent staging writes.

Runtime adopts the same verified open file without a second full SHA-256 pass.
Permissions are never cached. Factory/current packages use resumable validators.
Firmware sets `Platform::require_factory=true`; standalone simulation may omit a
factory directory. An available but corrupt factory catalog is never ignored.

Each publication stage returns control to the owner. Individual atomic filesystem
operations/durable writes and rare rollback/recovery paths remain synchronous;
install_publish_* counters measure publication stages separately. A byte quantum is not a strict
wall-clock guarantee on slow or failed media. Board stress validation is required.

## Memory budgets and launch

`Platform::memory` defines stable package admissibility. Do not populate it with current free heap: temporary memory pressure must not hide an installed package or trigger rollback. Optional `available_memory` is checked by Runtime at launch only, separately for internal RAM and PSRAM. Failure returns `resource_exhausted`, preserving the catalog and the previous app until ownership transfer. A verified installed update is not rolled back solely because activation runs out of memory; Core attempts the factory clock and records the launch error.

The Lua heap still cannot exceed `declared internal - 16 KiB`. The declaration additionally reserves estimated native manifest/component allocations, `LuaApp::Impl` (including published values), and Lua source at the loading peak. The Lua heap is reduced when necessary; its 16 KiB minimum remains. An older package whose actual native peak exceeds its declaration may now fail launch; package format and ContractRevision remain unchanged. Impl allocation failure is explicit, and failed launch releases the file and resources even before lifecycle.create.

Diagnostics distinguish `runtime_resident_bytes` (fixed Runtime, including ResourceManager and its buffers, already included in the platform baseline), native heap/peak estimates, and Lua used/peak. STL capacity estimates exclude allocator headers, fragmentation, stack, validation/scene bindings and hardware queues. The adapter must measure the full peak and largest free block; estimates do not guarantee total RAM.

## Time checkpoints and repeated validation

On a platform with `rtc_read`, a saved instant cannot establish the time after power loss. Core starts with an unset clock and the factory face prompts for synchronization. A valid RTC reading may arrive after boot. Manual clock adjustments and Companion sync take precedence over late RTC reads. Core skips periodic Flash checkpoints on these platforms. Diagnostics report `time_source` as `unset`, `rtc`, `companion`, `manual` or `checkpoint`. The RTC write status is reported separately by `time_status`.

The `rtc_read` adapter returns cached UTC seconds without blocking the Core owner thread.
Core accepts readings from 1700000000 through 4102444800 inclusive. If the adapter wakes
the owner when valid time becomes available, enable
[`Platform::rtc_wakes_core`](ALARMS.md#integration) to skip one-second RTC checks for armed
alarms. Routine cache updates need no wakeup.

### Time source and last synchronization

An authenticated client can read two fields through `settings_get`. Both are read-only. Passing either key to `settings_set` returns `invalid_argument`.

| Field | Value |
|---|---|
| `time_source` | Current time source. `unset` means no time is available, `checkpoint` indicates approximate time after restart, `rtc` indicates a hardware clock reading, `companion` means Core accepted a `time_set` request and `manual` indicates a manual adjustment on the watch |
| `last_sync_utc` | Decimal Unix UTC seconds from the last successful `time_set` request. The string `0` means there is no confirmed history |

UI components declaring `system.settings.read` can read the same `time_source` through the [Lua API](LUA-API.md). Core computes its value on every read. A `settings_set` request for this key returns `invalid_argument`.

For an active UI component that read `time_source`, Runtime tracks a single pending `time_changed` flag. While it is set, `nextWake()` requests an immediate tick. This adds no RTC polling. Adapters advertising `rtc_wakes_core` must wake Core when a valid reading becomes available.

Manual adjustments and `time_set` requests accept the same UTC range from 1700000000 through 4102444800 seconds inclusive. While an RTC write is pending, Core rejects the next adjustment with `invalid_state`. If saving `epoch` fails, the clock and its source remain unchanged. Once the save succeeds, Core accepts the new time, notifies subscribers and recalculates alarms. An RTC failure does not undo the change. Core determines the time source anew on restart.

Only a confirmed Companion request updates `last_sync_utc` and the last sync date. Manual adjustments preserve this history even when the RTC confirms the write. On platforms with `rtc_set`, Core records a Companion sync once `rtc_result` confirms the write. While the operation is pending, after a failure or after a timeout, the previous date remains visible. The current `time_source` can already be `companion`. Core must observe confirmation within the first 5,000 ms of the request. An acknowledgement first observed at or after the deadline counts as a timeout, even if the adapter already reports success. Without `rtc_set`, saving the time in Core completes the sync. Boot RTC readings and periodic checkpoints leave the history unchanged.

Core atomically replaces a single 16-byte record in `last-sync.bin`. The `FTS1` signature precedes UTC (`u64`) and the CRC32 of the first 12 bytes (`u32`), both little-endian. Core ignores damaged records. If the history write fails, the current session keeps the confirmed sync in memory. After restart, Core can only report the last saved record. Diagnostics include `last_sync_storage_error` on read or write failure and omit it again after a successful write.

For the settings role with `system.settings.read`, the `settings:last_sync_date` binding uses the current UTC offset and date format. A dash indicates missing history. On the factory face, `clock.warning` indicates approximate time only when the source is `checkpoint`. An RTC device never takes its current time from the sync history.

### Periodic checkpoints

The following checkpoint policy applies to platforms without `rtc_read`.

Core saves `epoch` from `tick()` every 60 seconds. `nextWake()` includes this deadline independently of the frame rate. The `scene()` method never writes it. Manual adjustments and `time_set` requests save immediately and schedule the next checkpoint 60 seconds later. If a write fails, the clock continues running in RAM. Core retries after 60 seconds for the first failure and 120 seconds for the second. After three failures it stops retrying until a successful time adjustment or restart.

Core schedules writes and retries only within the accepted UTC range, through 4102444800 inclusive. If a delayed `tick()` runs past this limit, Core keeps the previous file and clears the deadline without reporting an I/O failure. The clock keeps running. The `time_status` response reports the current extrapolated time, so it can exceed the range accepted by `time_set`. Alarms and the system calendar do not trust such values.

Diagnostics report successful writes by this Core in `epoch_durable_writes`, errors in `epoch_write_errors` and disabled periodic writes in `epoch_checkpoint_disabled`. On restart Core reports `checkpoint` as the source of the last valid saved time. The factory watch face warns that this time is approximate. The checkpoint cannot account for time without power. After a failure, delay or crossing the UTC limit, the saved time can lag by more than the usual 60 seconds. The file format is unchanged. Core still ignores damaged or out-of-range timestamps.

Source inspection of revision 3275a64 shows three complete candidate reads during commit: transfer SHA, Core inspect and PackageManager inspect. Both digests now share one body pass; index validation adds its own reads. The large-package test checks the exact byte count. Prepared installation passes the same open file to Runtime. Ordinary `Core::launch` and `package_read` use call-scoped `locate(..., File&, Package&)` to retain the validated open file until handoff/read without a second SHA. Runtime checks the file for changes before handoff. Catalog and permissions are not cached; a later call validates again. Factory lookup and role-activation fallback may still validate other packages repeatedly; there is no global cache.

Adapters for filesystems that prohibit renaming an open file set `Platform::rename_open_files=false`. PackageManager validates staging identity and revision, closes both read handles, renames, then reopens the moved object and checks size/content mtime before publishing the ref. This requires exclusive filesystem ownership and runs entirely on the Core owner; external writers are forbidden. Rename may change ctime, so it is not compared afterward. Package still references the same File; no SHA pass is repeated. Rename/reopen failure leaves the current ref unpublished and recovery retains the old package. ESP LittleFS enables this mode; Windows/POSIX retain the open handle by default. Host async-install tests exercise both path families through separate Core/PackageManager fixtures.

After validating the bounded header, the frame parser reserves the complete frame size. This avoids geometric byte-vector growth to 8192 bytes for a 4116-byte frame; `bufferCapacity()` is available to adapter diagnostics. `reset()` clears session data while retaining bounded capacity for reuse. Regression tests cover byte-at-a-time input and ten maximum frames. `last_ble_policy_error` separately retains hardware preflight failure when restoring or changing policy; a radio failure does not block local Runtime or USB.

Clock bindings use `gmtime_r` and numeric `snprintf` for the existing `HH:MM` and `DD.MM.YYYY`, avoiding the general `strftime` formatter and its timezone-parser dependencies. Tests cover UTC offsets −12..+14, day/year rollover and February 29. Seconds display was neither added nor removed.

## Base screens and power-on

[Spark system screens](UI-LAYOUT.md) use a 280×240 canvas with clearance for the rounded active area. Clock is a declarative watchface without Lua. By default the clock refreshes once a minute. With `show_seconds=1`, the built-in clock wakes on whole seconds while visible and synchronized. The `time.read` text binding remains `HH:MM`. The FlinT mark appears at power-on. The OS supplies board configuration, GPIO and the hardware touch driver.

Apps lists `app` components. Watch faces lists `watchface` components with the `clock` role. A package with both component types keeps its app row. The launcher row and the hold gesture open the same chooser. Back restores the previous screen and its scroll position.

The clock chooser requires `CapTouchEvents` and the [Watch faces app](../../system/watchfaces.json). A touch adapter can advertise this capability without Lua. Core schedules a 600 ms hold through `nextWake()`. Movement exceeding 8 px across both axes before the deadline cancels the hold. If `tick()` is delayed, Core checks the move or release timestamp (`InputEvent::at`) before processing displacement. At or after 600 ms an eligible hold opens the chooser. A zero timestamp uses the processing time. One auxiliary Runtime alternates between the chooser app and a full-screen preview. The catalog caches up to 12 names and component targets per page, filtered to `watchface` components with the `clock` role. A catalog or foreground change cancels the pending choice. A face launched while the chooser or preview is open receives its first gesture even before the next `tick()` or `scene()`. Preview bindings use the candidate’s own declarations. A Lua preview shows the initial frame only. Its isolated host provides a read-only snapshot of `time.read` and `utc_offset_minutes` from `system.settings.read` when declared. It supplies no input, storage access, device control or subsequent updates. The text bindings `${time.read}`, `${time.date}` and `${settings:utc_offset}` use this same snapshot until the next preview opens. Other settings bindings continue to use current values. Applying the face launches it with the foreground host and checks the frame before saving the role. The `clock_chooser` test compares preview and foreground pixels.

For accessible controls, call `Core::clockChooserState() const` on the owner thread after a successful `scene()` and before the next input or tick. The optional snapshot owns its strings. Clear the controls when it is empty, including after exit, a catalog or caller change, or a system dialog taking priority. `target` is the full `package/component` and `name` is the card name before visual clipping. `index` starts at 1 across all `count` faces, independent of the 12-item cache. `selected` corresponds to **Current**. Use `done` to choose **Done** or **Apply**. When another app opened the chooser, the current face can still require **Apply**. `error` is empty or contains the localized card message. With `preview` set, expose only the tap to return to the card. Route controls through ordinary touch events.

The chooser and Companion `role_set` share the same recovery path for an explicit clock selection. Companion uses that path for explicit launcher and settings assignments too. Core checks the first frame before saving the assignment. On success the selected component stays in the foreground. After a restart the saved clock opens as usual. The factory launcher restores its saved list position if the catalog is unchanged. A missing target leaves the running instance alone. If launch has already replaced it and activation, rendering or saving fails, Core stops the candidate and relaunches the prior package and component in the same foreground runtime. If that fails, or the startup splash was still active, Core tries the saved clock and then the factory clock. The original error is reported to the caller. A relaunch resets transient Lua state.

With `Platform::system_ui` enabled, Core recognizes downward swipes starting in the top 28 pixels of a watchface. On release, downward travel must reach 48 pixels and at least 1.5 times the horizontal distance. Taps and horizontal drags follow the usual input path. The factory `system.status/quick` presentation works without Lua. Core checks the watchface generation and gives pairing priority before dispatch. Brightness and sound changes share validation and platform callbacks with system settings. Rebuild the factory packages alongside Core for integration.

On a declarative watchface, swipe left anywhere to open Apps. Core waits for at least 12 px of predominantly leftward travel before loading the preview. Scripted watchfaces keep the rightmost 36 px for navigation and receive other touches outside system gestures. The panel tracks the full displacement from the first contact. Travel over 48 px or leftward velocity over 250 px/s commits. A fast rightward reversal cancels. Release uses a critically damped spring with a 220 ms response and retained velocity; a new touch grabs the current position. When the preview is one pixel from its open position and moving toward it, Core draws it flush with the screen edge and schedules launcher activation on the next tick without a frame delay. A new drag can still take over before activation. A fresh tap in the last 8 px of a committed preview is delivered only after the same built-in launcher opens with the same package and catalog. Core corrects the coordinates for the visible offset. Cancellation, loss of focus or movement beyond 8 px cancels the tap. For an aligned preview on immutable factory storage, `Core::continuesLauncherTouch` lets the host recognize a new raw contact acquired during that activation, until the next tick. Already posted events retain their original generation. When a live preview cannot be loaded, Core can still show a heading and complete the gesture.

An adapter with `system_ui` and `read_only_factory` can call `Core::prewarmLauncherPreview()` on the owner thread between frames after the built-in clock appears. With motion enabled and the saved rows in the indexed catalog window, it validates the built-in launcher and runs its restricted preview once. The optional input probe runs between validation and Lua startup. An interruption permits one retry. The hook requests no wake and returns true for work attempted, including a miss.

Core keeps the initial drawing commands, package digest and catalog revision. During idle preparation it may also keep the Lua compiler output in a private 8 KiB buffer. Core closes the file and destroys the preview VM before returning. A change to the locale, theme, catalog, first visible row or button focus invalidates the snapshot. A clock update or a change to the seconds setting preserves the preview and pending tap. Missing snapshots use the normal live path. Opening Apps still resolves the selected provider and checks the package and memory budget.

Only the indexed, read-only factory launcher requests an 8 KiB read buffer from the C library. Core starts a fresh VM. It can reuse code compiled in this process only for the same `system.launcher/main` app with the same full package digest. Package scripts remain text-only. If the compiler output exceeds the buffer, memory is tight or loading the saved code fails before execution, the normal text path is available. Execution errors never trigger a second run.

Core keeps the first visible row and button focus of the factory `system.launcher/main` in RAM for the current catalog revision. Scrolling writes nothing to flash. The preview and foreground launcher start at the same position and resolve labels, icons and targets from the catalog. Only the foreground launcher updates the position. A new Core or a catalog change clears it. Rebuild the factory launcher with Core to enable this behaviour.

[Apps](../../system/scripts/launcher.lua) shows four full 56 px rows and recycles five slots during scrolling. Each row contains a 48×48 icon and a label up to 164 px wide. A press highlights the row. Leaving the row or moving more than 8 px across both axes cancels activation. Touching the list during inertia stops it. A right swipe of at least 56 px and at least 1.5 times the vertical displacement returns to the clock. Apps reserves the bottom 8 px for Home.

If the driver reports an error from `Platform::brightness_apply`, Core closes the open app details page. Even if the user released the confirmation button in the same tick, Core cancels the pending removal before changing the catalog. Reopen the app details to try again. A successful brightness change leaves the page open.

After release, the [transition from Clock to Apps](../../src/core_touch.cpp) requests another frame after 18 ms. [List scrolling](../../system/scripts/touch.lua) uses a 24 ms interval and settles on full rows. Both split elapsed time into steps of up to 8 ms. Clock transitions process up to 96 ms per frame and the list up to 48 ms.

[Settings](../../system/scripts/settings.lua) v11 reuses five card surfaces for the main list, Display, Date & time and Power. The main list has 40 px cards on a 45 px pitch. Bluetooth and Language act directly. Unavailable Bluetooth has a muted label and no action. Swipe right to go back one level.

Factory `system.settings/main` v11 and `system.status/brightness` v10 work together. The internal `brightness` action opens a system editor over the running Settings instance. It uses the quick panel presentation mechanism and checks ownership, modal priority and release inside the button before saving through `systemSetting`. Driver acknowledgements update the view without an extra Lua timer. Third-party apps cannot invoke this action.

While the brightness editor is open, a minute change does not schedule a redraw. Core retries a failed brightness request once a second without requesting another frame for the same failure. Recovery refreshes the displayed level. Changing sound leaves any brightness save error visible.

Display reads `${settings:screen_timeout_s}` at render time without polling. It also controls seconds and animations. Animations shows the inverse of the saved `reduce_motion` flag and reports a temporary profile restriction separately. Date & time contains the UTC offset (−/+ in 15-minute steps), time and date formats, week start and last sync date. The app uses `CapTouchBounds` to cancel taps that leave their target and `CapPreferenceEvents` to refresh when preferences change.

With `reduce_motion=1` the clock stays still until release. Core skips preview loading, and the list scrolls without inertia or overscroll. The boot mark appears immediately. Only factory Settings can write these values, only during a successful release/up callback. Core applies queued actions after Lua returns through its existing validated handlers.

`Platform::power_on` defaults to false; the OS adapter sets it only for `ESP_RST_POWERON`. Core checks the selected clock, launches protected `system.boot/main`, assembles its mark over 220 ms with ease-out Bezier (0.23,1,0.32,1), then restores the clock 700 ms after the first scene. Sleep wakeup, software reset, watchdog and brownout skip it. The introduction neither simulates loading percentages nor blocks commands.

### Operations, errors and pairing

`Platform::system_ui` opts into protected `system.operations` and `system.status`. Firmware enables it; hosts default to no additional notices. The quick panel and messages share a single declarative Runtime during presentation. Foreground execution continues. Messages use built-in primitives/fonts, with no extra framebuffer or tasks.

During package reception and verification, Operations shows a percentage and a data count in KiB. The percentage disappears during publication. The action button is inactive while saving or removing a package. Progress redraws are limited to 100 ms intervals; phase changes appear immediately. Results close after 1500 ms or Done. Touch Cancel before publication discards the staged transfer and rejects chunks and commit until a new install_begin. An integrity failure also discards the invalid upload. A disconnected client can resume an interrupted transfer. Atomic publication already started is not cancelled. Disconnect or 15 seconds without blocks displays interruption; presentation timeout does not delete staging. Before synchronous removal, an owner-thread `Platform::present` paint sink displays “Removing data”; the normal loop then shows the result. No percentage is simulated. The callback may paint the prepared Scene, but must not reenter lifecycle/package operations.

Status reports application failure and clock recovery, durably changed access, and the code/BLE address of pending pairing. Application, permission and scope are separate; long fields are shortened, with full details in Flare. Touch buttons dismiss/return; pending pairing can be rejected. Existing Flare dialogs still confirm pairing, permissions and dangerous remote actions. Presentation itself grants no access. Firmware recovery remains independent of Core, packages and framebuffer.

[Host UI checks](UI-LAYOUT.md) include `quick_settings`, `touch_navigation`, `system_ui` and `services_ui`. The last covers selection, service commands, touch cancellation and instance changes before release. Physical readability, touch drivers, frame timing, SPI and power require hardware validation. Consumers compiling Core sources explicitly must add `src/core_ui.cpp` and `src/core_touch.cpp` alongside the current SDK resource sources.

Hardware readings use the bounded Sensor Broker in the same Core; Runtime authorizes persistent services through trusted Core. See [Sensors](SENSORS.md) for the typed API, lifecycle and migration contract.

[FLM3 components and background services](BACKGROUND-SERVICES.md): separate VMs, instance-bound authorization, one authoritative Sensor Broker and one fixed CPU pool shared by services; foreground has its own budget.
