# Changelog

All notable changes to Flint IgniteSDK are documented here.
The format follows Keep a Changelog.

## [Unreleased]

### Fixed
- Honor an active-screen PWR unlock when the display adapter reports focus loss before the next Core tick. Pairing and owner changes still take priority.
- Preview Lua watch faces and apps with `ignite run` without simulated presses by default. Use `--press-every 24` to restore the previous input schedule. Unsupported presses now report the component requirements.
- Report a Core-only time update on platforms with a read-only RTC. An earlier RTC boot reading no longer counts as confirmation of a subsequent write.
- Apply date, hour and week-start changes from Companion to the open Events screen. Unsaved titles and times stay in place, including while holding a time button. Rebuild Core and the factory calendar together.
- Keep the complete event time inside Spark agenda rows and ellipsize wide titles to fit the card. The editor shows the full title.
- Correct the Watch only exit instructions in both UI guides. Tapping Exit in Quick settings immediately selects Balanced.
- Keep Companion settings readable when many packages have saved service autostart preferences. Core omits those internal records from `settings_get`.
- Refresh the open Settings page after a successful change from Flare, without restarting the page or polling for changes.
- Restore the previous app or watch face when a Companion clock selection fails after launch. Both Companion and the on-watch chooser check the first frame before saving the choice.
- Prevent taps on the Spark Apps scroll indicator from opening a row. Show the package ID when the built-in font can display only replacement glyphs or spaces for an app name.
- Reopen simulator storage after a package transfer was interrupted during replacement. Reject unrelated backup files before starting Core.
- Keep live grants and running services when installation fails before publication. Restore the current grants on disk and report restoration failures in `install_grant_restore_error`. Power loss between writes can leave the previous version without grants after restart.
- Preserve the received bytes and resume offset of a partial package upload when starting its replacement fails. After a restart, Core keeps the previous upload until the new metadata has been published.
- Preserve the installed package and its existing rollback target if an update fails or stops before publication. After publication, Core and persistent simulator scenarios recover the new rollback target even if cleanup was interrupted.
- Match the Russian and English setup guides to Flare’s installation, sensor permissions, service controls and CPU/RAM sharing. Clarify where to stop a service on the watch.
- Restore the same Apps rows and button focus when returning from an app or swiping in from the Spark watch face. The preview matches the reopened list. Restarting Core or changing the catalog resets the position.
- Keep the UTC offset shown in a Lua watch face preview in sync with its captured time and date. Reopening the preview picks up any offset change.
- Cancel a deletion in Spark Events when the finger leaves **Delete** and returns before release, even if Core receives the entire gesture in one tick. The editor and confirmation also run within a 31 KiB Lua heap on the host. Rebuild Core and the factory calendar together.
- Preserve selected roles, service autostart and permissions when package removal fails before commit. Retry interrupted cleanup at startup without restoring a removed package’s settings. Rebuild C++ consumers for the optional cleanup callbacks in `PackageManager::remove` and `begin`.
- Re-enabling the Ignite schema in VS Code after an extension update or move now replaces stale paths for the current project and preserves other schema associations.
- Validate the first UI node as a rectangle in the project schema. Editors now flag a missing `kind`, invalid field types and unexpected properties on the 280×240 root.
- Index the full read-only Spark factory so launcher preview can warm up regardless of directory order and service queries can skip a service-free factory. Store relative filenames and share the 32-entry limit with factory ID protection.
- Use high-resolution thread CPU time where available so host preemption does not exhaust service budgets in CLI scenarios. Report the actual service state, reason and error when `expect_service` fails.
- Give the watch face created by `ignite init` the `clock` role so it can be selected in Watch faces and restored at startup. For an existing project intended as a clock, set `"role": "clock"` on the watchface component and rebuild the package.
- Preserve the first swipe after an external launch or clock role change replaces the Spark watch face chooser or preview, even before the next tick or frame.
- Keep stock Calendar dates and Calculator actions legible with alternate Ignite colours. Distinguish pending and held operations, show Timer reset and Stopwatch save presses, and name save failures in Russian.
- Reject theme and locale values that exceed the runtime entry, byte or section limits during package compilation.
- Shorten the Spark watch face preview action in both languages. Preview errors still replace the action label.
- Use touch timestamps to open the Spark watch face chooser after a 600 ms hold even when a later swipe reaches Core before a delayed tick.
- Show inactive Timer controls at both duration limits. Use Spark theme colors and consistent press feedback in Timer, Calculator and Calendar, and align Stopwatch actions with their touch targets.
- Keep scrolling Apps tiles clear of Spark’s rounded corners and exclude the lower margin from taps. Align the alarm editor and watchface chooser with the system header and button grid.
- Keep all five Spark guides usable after relocation by installing the projects, previews and both font licenses with the SDK.
- Keep pairing and package prompts in control when an alarm interrupts a Spark gesture. Resume a live alert as soon as the prompt closes and discard interrupted touches.
- Find bundled preview packages when launching `ignite-run` directly through PATH.
- Resolve system temporary directory aliases for automatic scenario storage. Explicit `--storage` paths still reject symbolic links.
- Isolate VS Code previews from saved packages. Build verifies package identity and rejects links before replacing an output. Enable the Ignite schema per project to keep unrelated JSON projects in mixed workspaces independent.
- Find the installed validator and simulator next to the actual CLI script when invoking `ignite` through a symbolic link.
- Recalculate pending local alarms after time zone and clock corrections, including a wrong year, and suppress repeat alerts on processed dates across restarts. The unreleased alarm file changes from `FLA1` to `FLA2`. [Back up and recreate development alarms](docs/en/ALARMS.md#integration) when upgrading.
- Keep Spark running when the Python Companion client reopens its built-in USB Serial/JTAG port on Linux. The client no longer pulses the reset lines during connection.
- Preview declarative apps and watchfaces with `ignite run`, including the project from `ignite init`. Select a component, initial time and English or Russian locale. The SDK ships the preview theme and locale packages alongside `ignite-run`. Synthetic frame presses remain limited to Lua.
- Skip one-second alarm retries while waiting for valid time on adapters that set [`Platform::rtc_wakes_core`](docs/en/ALARMS.md#integration). Other adapters keep the existing schedule. Rebuild C++ consumers with the updated header.
- Keep the clock unset on RTC-equipped devices until a valid reading or synchronization arrives. Report the source in diagnostics and apply small manual brightness changes exactly.
- Validate a rollback target and stage its reference before changing permissions or stopping an app. Reload the selected theme and locale after rollback. Report failed factory role activation or rendering during recovery.
- Discard corrupt and explicitly cancelled uploads while retaining interrupted transfers for resume. A retry of a rejected transfer starts at byte zero.
- Repaint changed package images and fonts even when the scene uses the same resource numbers.
- Reclaim revoked permission entries, service records and shared state on uninstall. Complete interrupted data cleanup before allowing the same package ID to be installed again. Failed service starts now report the cause.
- Preserve the first completed tap on a nearly open Apps preview and identify new contacts captured while the same launcher is starting. Reversing a drag or changing the catalog cancels the tap.
- Finish the last pixel of an opening Apps preview before launcher startup so it no longer pauses just short of the edge.
- Keep the clock still throughout a swipe when Reduce motion is on, skip loading the preview and prevent list overscroll in this mode.
- Avoid repeated package scans when refreshing Services, including empty lists. A platform with immutable factory contents can enable `Platform::read_only_factory` to index providers during catalog discovery. Target packages, permissions and launch budgets are still checked. An idle foreground input tick no longer resolves a package principal just to poll empty queues.
- Reject package and preview paths that overwrite project inputs, including hard links, in the SDK build tools and the compiler used by Flare Studio.
- Keep IPC messages accepted during a service pause or just after resume, including the policy notification queued when leaving low-energy mode. Stopping the service still discards its inbox.
- Preserve installed and rollback versions when storage reads fail or a boot lacks enough memory for the current package. Updates still require the same declared publisher and a higher version in low-memory mode. Cleanup skips incomplete reference scans and leaves unrelated `.ignit` files alone.
- Allow text bindings whose final UTF-8 output fits 192 bytes even when a long early substitution is followed by shorter ones.
- Prevent ready background services from losing turns when the shared budget runs out. Wake the Core for a service that fits the remaining instruction budget without waiting for a full model quantum.
- Refresh monotonic time before dispatch after autostart loading or shared-state persistence, preventing a new service from faulting with `invalid_state` when time advances inside a Core pass. Report zero current instance memory after stop while retaining peak statistics.
- Keep long thermometer values and system presentation text in explicit regions. Add optional `overflow` text boxes (`clip`, `wrap`, `ellipsis`); free positioning remains unchanged. Breaking development contract `0x20261115` requires rebuilding packages, factory, OS and Flare together without erasing user data. See [text layout](docs/en/UI-LAYOUT.md).
- Convert fractional thermometer readings to text before publishing UI values; the executable documentation scenario now exercises UI delivery and permission revocation.
- Reserve one existing inbox slot for an accepted shared-state flush so the requesting component receives the matching success or I/O error even when other events fill the queue.
- Label shared thermometer values as last-known readings, so stopping its collector cannot leave a false freshness claim in the UI.
- Skip allocating background infrastructure when the configured service pool cannot hold it; the foreground remains available.
- Release service resources on pause/resume callback faults, persist the crash autostart latch, preserve unrelated owners on package removal, and retain sensor conversion deadlines without busy polling deferred service events.
- Preserve incompatible installed package objects, references and private state across firmware contract changes; explicit launch reports incompatible_contract instead of treating incompatibility as storage corruption.
- Keep revocation denied in RAM if durable persistence fails, suppress pending readings after revoke, and distinguish saved output policy from failed hardware acknowledgement.

### Added
- Lua screens that read `time_source` receive one `time_changed` event for pending changes to UTC, offset or time preferences. Refresh on resume to subscribe again. Rebuild C++ consumers with the updated Runtime.
- Lua apps and watch faces declaring `system.settings.read` can read `time_source` to distinguish approximate time after a restart from RTC or Companion time and detect an unset clock.
- Add World Clock as an installable Ignite app with three saved UTC offsets, local day differences, 12/24-hour display and a warning for restored time.
- Swipe left in Spark quick settings for a white-screen flashlight, a temporary touch guard and Bluetooth status. The optional `Platform::ble_link_state` reports a cached GAP state, including advertising and connections to any peer. Without it, the panel shows the local setting. Both pages work without Lua. Rebuild C++ consumers, Core and factory `system.status` v7 together. [OS adapters](docs/en/UI-LAYOUT.md#second-quick-settings-page) can use `Core::consumePowerButton` to release the guard on an active display while preserving wake from screen off.
- Show when Spark last synchronized its clock and warn when the factory face is running from a saved checkpoint. Companion can read `last_sync_utc` and `time_source` with `settings_get`. Rebuild Core and factory packages together.
- Open Quick settings from the Spark watch face to see the active power profile and switch directly to Economy. Turning Economy off selects Balanced. Watch only has distinct Exit and Economy actions.
- Choose the hour format, date order and first day of the week in [Settings → Formats](docs/en/UI-LAYOUT.md#time-and-date-formats) or through Companion. The stock clock and its preview show the chosen date and hour format, including AM/PM for 12-hour time. Events v2 follows the first weekday and local date and time formats without changing stored events.
- Check candidate SDK revisions in ESP32-S3 and Linux Flare builds, compare their factory packages and report proposed submodule updates in GitHub Actions.
- Add five persistent Spark power profiles. Factory Settings and Flare select a profile directly, preserving the user's display, motion and sound preferences.
- Browse months and manage up to 16 local events in [Events](docs/en/SYSTEM-CALENDAR.md). The optional [Calendar example](docs/en/CALENDAR.md) keeps its own launcher entry. Rebuild Core and factory packages together.
- Run a [system countdown](docs/en/SYSTEM-TIMER.md) across apps with pause, resume, reset and a repeatable alert. Countdown and the optional [Timer example](docs/en/TIMER.md) have distinct launcher entries. Rebuild Core and factory packages together. Add `src/core_timer.cpp` to explicit source lists. `Core::alarmRinging()` now includes countdown alerts.
- Give all four Spark example apps and six stock packages matching 48 px artwork and explicit A4 masks. Verify both existing icon modes against the actual launcher in both languages.
- Ship the matching factory packages, system sources and localized Spark screen captures in the installed SDK. Lua-free installations include only declarative factory packages.
- Add a [Spark UI overview](docs/spark-ui.png) at native resolution and print density, with [layout and host checks](docs/en/UI-LAYOUT.md) for screen clearance, press feedback and touch targets.
- Schedule up to three [local alarms](docs/en/ALARMS.md) with weekday repeats, five-minute snooze and mute-aware alerts across apps. Rebuild Core and factory packages together. Consumers with explicit source lists must add `src/core_alarms.cpp`.
- Hold the Spark clock to browse installed clock faces, preview them full-screen, save a selection or return to the built-in face. The chooser works on touch-enabled builds with or without Lua.
- Swipe down from the top of a Spark watchface to adjust brightness, toggle silent mode or open Settings. The quick panel works without Lua and disables controls that the host cannot provide. Rebuild the factory packages together with Core.
- OS adapters can read the current reduced motion preference with `Core::reducedMotion()` on the Core owner thread.
- Install prebuilt Spark packages under `share/FlintIgniteSDK/examples/` for eight declarative watchfaces and, in Lua builds, two scripted watchfaces and four apps.
- Compare generated OS and Flare factory directories with `tools/compare_factory.py`. The report identifies missing, unexpected, corrupt and byte-different packages.
  Both copies must pass the SDK header checks even when their bytes and checksums agree.
- Run `ignite doctor` in a checkout or installed SDK to diagnose Python, Pillow, package compilation, native tools, registry fingerprints and counts, contract revisions, simulator capabilities and bundled preview packages. Use `--json` for CI.
- Choose a 5, 10, 15, 30 or 60 second screen timeout in factory Settings or through authenticated Companion settings. The default is 15 seconds. OS adapters can read the saved preference with `Core::screenTimeoutSeconds()`.
- Add FlinT Ignite Tools for VS Code with project schema validation, Lua highlighting and completions, installed SDK diagnostics, nested project selection and previews for declarative screens, Lua and replayed scenarios. Problems links to failing scenario steps.
- Provide a JSON Schema for editor completion and validation of Ignite projects, with regression checks against example and system projects.
- Inspect validated Ignite packages with `ignite inspect` in a checkout or installed SDK. View section sizes, components and scoped permissions in a table or apply package, resource and declared budget limits in CI with `--json`.
- Add ten installable [Spark watchfaces](docs/en/WATCHFACES.md), including the analog FlinT Classic and the three time tracks of Orbit. Lua previews can read a snapshot of the clock and UTC offset with declared permissions. Rebuild Core for the updated previews.
- Add the [Spark Calculator](docs/en/CALCULATOR.md) Ignite example with a touch keypad, decimal arithmetic, editable input and English and Russian error messages.
- Add the [Stopwatch example](docs/en/STOPWATCH.md) with touch controls, eight lap times and a saved result that can be resumed after relaunch.
- Profile declarative and Lua screens with `ignite profile` using the same component, clock and locale as `ignite run`. Compare dirty area, paint operations and memory with `ignite profile-diff`. Both commands can create a JSON report without overwriting existing files.
- Documentation checks for local/cross-repository links, anchors, config examples, generated registry drift and compiled/replayed examples.
- Add the [Spark Calendar](docs/en/CALENDAR.md) Ignite example with Monday-first months, a local date highlight, a Today button and a time sync prompt.
- Isolated per-component background Lua services, explicit execute/autostart consent, model-bounded memory and one fixed shared service CPU pool, independent of foreground budgets.
- Typed same-package IPC, atomic revision-checked RAM state, asynchronous globally throttled persistence and bounded six-reading thermometer history.
- Bounded typed sensor contracts, a Core-owned Sensor Broker, asynchronous refresh/subscriptions, coherent snapshots and deterministic simulation/scenario controls.
- Lua ignite.sensors catalog/read/refresh/subscribe/unsubscribe with real callbacks, shared tick budgets and lifecycle cancellation; narrow beep and temporary brightness APIs.
- Explicit, expiring Companion sensor diagnostics and asynchronous RTC time-status acknowledgement; automatic-brightness policy through system demand.
- FLIM v2 prepared images: A4 thematic masks, variable INDEX8 palettes with RGB565/A8 entries, and RGB565+A8 pixels; desktop conversion, preview and strict resource validation.
- Application icon declarations, theme variant selection, bounded file cache and a 48 px launcher grid with standard-icon fallback.
- Touch navigation, scrolling, interactive factory screens, operation progress and protected boot/status presentations.
- Add an installable [Timer](docs/en/TIMER.md) with adjustable intervals, pause, repeat and an optional device tone while the app stays open.
- Build-local, atomic and idempotent registry, factory-package and example generation shared by SDK and firmware builds.
- Regression coverage for malformed images, clipping, theme/cache invalidation, large catalogs, touch and generation isolation.

### Changed
- Reduce Lua memory pressure in the factory Countdown (`system.timer` version 2). English and Russian views run within a 31 KiB Lua heap in host tests.
- Let display adapters omit the stock watch face redraw deadline after panel shutdown. Rebuild C++ consumers for the new signature. Calls to `Core::nextWake()` use the visible-screen schedule by default.
- Reduce Lua memory use when opening and scrolling the Spark Apps list. The launcher now reuses the first row’s node IDs to locate the other rows.
- Show four full rows in Apps with a clear swipe back to the right. Catch a moving list without launching a row and scroll the last row without leaving Apps.
- Group installed watch faces in one Watch faces app. Open it from Apps or hold the current face. Installing another face no longer adds a separate launcher tile. Rebuild the factory partition alongside Core.
- Project builds now write only the package, preventing image previews from overwriting unrelated files. Remove `resources[].preview` from `project.json` and use [`flim.py --preview`](docs/en/FLIM.md) separately. The compiler and editor schema reject the removed field.
- Breaking change for simulator users with persistent storage. `ignite run` and `ignite-run` create a dedicated `.ignite-simulator` directory under the selected storage path. Existing files at the parent level are left untouched. Start a new simulation to initialize fresh state. See [simulator storage](docs/en/SDK.md).
- Shorten the slide from Clock to Apps and request frames every 18 ms during settling. Reuse up to 8 KiB of locally compiled launcher code from the idle preview and buffer factory reads. Each opening still validates the package and starts a fresh Lua VM.
- Let the built-in clock prepare an Apps preview during idle time. Reuse the initial scene across swipes, refresh translated tile labels during a drag and keep the active translation if saving a new selection fails.
- Let device adapters validate the first two built-in Apps icons during idle time after the clock appears. The first swipe reuses the existing icon cache.
- Batch reads of partially visible launcher icons and reuse validated icons from immutable factory packages across app switches. Theme and catalog changes still invalidate the cache.
- Swipe up from the bottom edge of an app to return to the selected watchface. The built-in clock no longer duplicates the home screen in Apps. One or two apps use full-width tiles.
- Show optional seconds on the built-in clock. Settings now places the language switch in the header and exposes the persistent `show_seconds` switch.
- Refresh the factory screens for Spark's rounded display. The clock keeps a right-edge swipe cue. Apps uses two columns, a full-width final tile for odd counts and themed icons. Settings separates UTC controls. Services rechecks the selected instance before executing an action.
- Reuse validated icon files when the built-in launcher takes over its preview on a read-only factory volume. Motion now accounts for late frames in bounded steps.
- Reuse launcher rows and icon locations while the package catalog is unchanged. Opening Apps no longer scans all installed packages for every tile, and static swipe previews reuse their rendered scene until their bindings change.
- Swipe left anywhere on a declarative watchface to open Apps. Taps and vertical gestures leave the launcher unloaded. Scripted watchfaces keep their existing controls and edge navigation.
- Report `flint_spark` as the FlinT Spark profile in `hello`, `info` and `system.info`. Update Flare and the firmware together so their profile checks agree. FLCP v1, contract `0x20261115` and the package format are unchanged.
- Verify Ignite packages with fewer storage reads and hash full SHA-256 blocks directly, without increasing the per-pass read budget or changing the package format.
- Draw rounded UI panels as clipped row spans instead of testing every pixel, preserving the RGB565 output in both byte orders.
- Add canonical RU/EN audience routes, first-app/service walkthroughs, implemented Lua/registry references, contributor checks and source-verified user/recovery guides.
- Breaking development contract `0x20261115` and FLM3 manifests: move logic, budgets and permissions into components and rebuild all packages/consumers. Package envelope and nominal API/Companion versions remain 1; incompatible installed objects/references are retained. See [background-service migration](docs/en/BACKGROUND-SERVICES.md).
- Clip glyphs once per visible span and skip blending fully opaque text pixels, retaining identical RGB565 coverage and color.
- Ambient-light access requires persistent consent; temperature, pressure and humidity use persistent permissions. Foreground and services share one Sensor Broker with owner-bound handles. FLIM v2 is unchanged.
- List background services with one catalogue pass per page and one temporary row, reducing repeated package reads and stack use.
- Render alpha against the RGB565 canvas using bounded scratch storage without decoded-image caches or an additional framebuffer.
- Skip allocating platform UI bindings that the active component does not declare; rebuilding an unprivileged app's bindings no longer copies the locale and settings maps.
- Keep build outputs under `build/` and temporary artifacts under `temp/`.

### Removed
- Removed the ten obsolete `factory/*.ignit` snapshots. Generate packages from `system/` and point manual simulator runs at `build/generated/factory` as described in the [factory guide](factory/README.md).
