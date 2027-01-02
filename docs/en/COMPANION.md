# Companion Demand v1

## Flare compatibility

FlinT Spark reports `flint_spark` in the `hello` and `info` replies and via
`system.info`. Flare checks the profile ID during the handshake in addition to
the protocol and contract versions. Update Flare and the firmware together
using the same SDK revision. The ID change alone does not require rebuilding
compatible `.ignit` packages.

## Reading settings

`settings_get` returns public settings, including saved role selections such as
`role1` for the clock. Core keeps per-package `bg.` autostart records in
`settings.bin` and omits them from this reply. Read a service’s autostart state
with `services` and change it with `service_control`.

## Safe mode for one session

The device adapter sets `Platform::safe_mode = true` before constructing Core.
The default is `false`. The read-only `safe_mode` field in `settings_get` is
`1` in safe mode and `0` during normal operation. The `role1` through `role5`
entries still report the saved selections for a normal boot.

The factory clock shows “Safe mode” in the date slot. Core uses a factory theme
and locale. A saved factory Russian locale remains active, while a custom locale
falls back to the factory default. On devices with Lua, swipe down from the top
edge and open factory Settings. In Watch only, Balance changes the power profile.
**Restart the device normally to leave safe mode.**

The face picker, app launcher, custom roles and service execution are disabled.
`services` still reports saved autostart choices. `service_control` returns
`permission_denied`. In a compatible, authenticated Companion session, list
packages and use `remove` to uninstall the affected package. Removal clears its
data, grants, role selections and autostart. Other packages and preferences
remain intact. Explicit settings changes persist as usual. The separate
`recover` command resets role selections and exits Watch only. Safe mode
does not require that command. Storage or factory startup failures propagate
to the adapter through `Core::begin()`.

Before saving the reset, Core loads the factory theme, locale and clock
and checks the first frame. A load, render or write failure preserves the
previous role assignments and power profile. If the screen has already
changed, Core tries to relaunch the previous component. Relaunching loses
unsaved Lua state. The command does not end safe mode.

## Negotiation

Negotiate capability `256` through the existing `hello`. FLCP v1, existing method
IDs and `ContractRevision` stay unchanged; package compatibility is unaffected.
Ignore unknown optional capabilities. All integers are little-endian.

Requests/replies retain nonzero IDs. Events use `reply=0`, `id=0`, method 25 and
have no Error prefix. An event must never complete a pending request or reset its
timeout. Transports serialize complete frames; events may occur between replies.

| ID | Method | Request payload |
|---|---|---|
| 22 | companion_subscribe | u16 version=1, u8 enabled (0/1) |
| 23 | companion_bind | u16 version=1, u8 kind=1, u64 demandGeneration |
| 24 | companion_sample | u16 version=1, u8 kind=1, u64 demandGeneration, u32 cpu, u32 ram |
| 25 | companion_state | event only |

Kind 1 denotes CPU/RAM. Samples are hundredths of a percent (0..10000).
Event payload: `u16 version=1, u8 kind=1, u64 demandGeneration, u8 state,
u64 consumerGeneration, u32 sampleIntervalMs=2000, u32 ttlMs=10000`.
States: 0 = no active consumer, 1 = permission denied, 2 = demand active.
Subscribe delivers an initial snapshot. Four subscribers maximum; subscribing
again reuses the slot. Changes coalesce into the latest snapshot without an event
queue. Events are limited to one per subscriber per 100 ms except the immediate
initial snapshot. Snapshots fit within 64 bytes.

Subscribe/bind require an authenticated compatible Session with a nonzero ID.
Bindings identify the provider session, data kind and demand generation. Application
changes, suspend/resume, catalog changes and live permission changes invalidate
bindings and samples. Another session cannot replace a live binding; disconnect
or demand changes permit rebinding. Accept at most one sample per 1000 ms, with a
10-second TTL. SDK checks permissions on binding, reception and application reads.

Legacy metrics (16) remains session/consumer-bound for old clients, whose delayed
samples cannot carry a demand generation. New providers exclusively use methods
22–25. A foreign legacy request cannot replace an existing binding.

Core owns all state. Adapters call `takeCompanionEvent` only with TX capacity and
send complete frames. SDK has no FreeRTOS/USB/BLE dependency. Local applications
continue running without a provider.


## Logical session close

Capability `512` advertises `session_close` (26), an empty request with a normal
Error reply. It requires an authenticated compatible Session. ACK confirms removal
of that session's subscriptions, binding, external data and unfinished install
verification. It never rolls back an already published package.

On explicit disconnect Flare sends USB close and waits up to 100 ms for ACK without
blocking the GUI, then closes the port. Errors/timeouts leave the installation
outcome uncertain to the client; inspect the catalog after reconnect. BLE uses
hardware disconnect events. A new USB/BLE hello starts a new logical session even
without changing the physical connection.

Provider bindings have a 10-second lease from the last accepted sample, or from
initial bind before the first sample. Expiration releases the binding, changes the
generation and notifies remaining subscribers. Old-generation samples are rejected;
an inactive provider cannot retain the source indefinitely.

## BLE policy contract

Capability `CapBlePolicy` (1024) enables the `ble_enabled` key in `settings_get/settings_set`: string `1` enables BLE availability and `0` disables it. An absent value defaults to `1` so migration preserves wireless access. This is a separate persistent policy, independent of Companion consent. The SDK validates the value and hardware admissibility, persists settings atomically, then submits the intent to the adapter. Adapter diagnostics expose actual state and startup errors; accepting a setting does not mean hardware transition completion. Disabling invalidates BLE sessions and queues while retaining bond keys. To re-enable BLE, connect Flare over USB and set `ble_enabled` to `1`. FLCP and package ContractRevision remain unchanged.
