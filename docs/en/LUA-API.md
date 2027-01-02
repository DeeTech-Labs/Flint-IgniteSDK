# Lua API: implemented calls

[Index](INDEX.md) · [Canonical Russian](../ru/LUA-API.md) · [First application](APP-QUICKSTART.md)

Implementation owners are `src/lua_app.cpp`, `src/runtime.cpp`, `src/service_runtime.cpp`
and Core host bridges. This is implemented API, not every registry entry. Set component
`app_api:1`; sensors require `sensor_api:1`, IPC/state `ipc_api:1`. Each component declares
its own permissions; declarations do not grant access. Core selects installed identity.

## Context and errors

Integer error 0 means success; [generated codes](REGISTRY.md). Invalid argument types/counts,
timer ranges or sandbox exhaustion can raise a Lua callback fault instead of a normal error.
Handle returned errors; nil is not a measurement of zero. Services cannot prompt for grants.
Sensors and IPC/state reject loading-phase calls with `invalid_state`; service host calls
also reject load/pause/stop. Foreground schedule during load is supported; perform external
work from active callbacks for portable behavior. Service work starts at `event('start',0)`.

UI chunks must return `update(dt_ms,pressed)` (an empty function is valid with schedule0);
optional `event(kind,value,x,y,pointer,at)` receives logical coordinates, a pointer ID and monotonic time. For `touch_move` and `touch_up`, the arguments `minX,minY,maxX,maxY,minSum,minDiff,maxSum,maxDiff` give the [bounds of x, y, x+y and x−y](SDK.md) across the reported points. With App API,
focused input uses event. Timer delivery is `event('timer',id)`; [SDK](SDK.md) defines touch
fields/cancellation. Service events are start/pause/resume/stop, timer, sensor and IPC;
update runs only with schedule. Resume must recreate timers/subscriptions. Missed periods
do not replay indefinitely. [Lifecycle and reason values](BACKGROUND-SERVICES.md).
All callbacks in one tick share instruction/native budgets; input precedes sensor callbacks.
No service Scene/focus/UI APIs. Standard Lua libraries, require/load, OS/filesystem/network/
debug/native pointers are not exposed by the sandbox.

When a system modal opens, Core cancels each active contact whose `touch_down`
has reached the app. Match `touch_cancel` by `pointer` and clear the press
without activating the control. Core drops queued touch events, including
undelivered `touch_up` events. Clear all contacts on focus loss or suspension.

## Reading UTF-8

For a Lua app or watch face, set `app_api: 1` (`CapAppApi`, 128) and include
`CapUtf8Cursor` (262144) in `capabilities`. For example, 65 becomes 262209.
The function is absent without this bit and in all services. VS Code extension
0.1.1 adds completion and highlighting for the cursor.

`ignite.utf8_next(s, pos)` returns one Unicode scalar encoded as a UTF-8 string
and the next 1-based byte index. For `"Я!"`, position 1 yields `"Я", 3`,
position 3 yields `"!", 4`, and `#s + 1` yields only `nil`. A grapheme cluster
can require several calls.

Each call checks only the 1–4 bytes at `pos`, independently of locale. Strings
over 192 bytes (`MaxAppString`), wrong argument types, non-integer or out-of-range
positions and malformed sequences at the cursor raise a Lua error. Starting on
a continuation byte is invalid. The cursor accepts U+0000. API text fields
that reject embedded NUL still do so.

## Reads and timers

`ignite.read(name[,key]) -> string_or_integer_or_nil,error`:

| name / required permission | Result/context |
| --- | --- |
| `time.read` | UTC epoch seconds; UI/service, not a deadline clock |
| `time.monotonic` | monotonic milliseconds; UI/service |
| `system.info` | UI only. Omit the key or use `profile` for the profile ID (`flint_spark` on FlinT Spark). Use `build_id` for the firmware build ID. |
| `system.power.status` | backend keys voltage_mv, age_ms, measured_at_ms, status; UI |
| `system.locale.read`, `system.theme.read` | string selected by key; UI |
| `system.settings.read` | string/integer; utc_offset_minutes and ble_available are integer; UI |
| `packages.list` | bounded UI list; use catalog for selection |

The required permission has the same name. Unsupported names/backends return `not_supported`,
missing supported keys may return `source_unavailable`. Do not infer charging/SOC. Service
read supports only time from this table; it does not expose Companion data.

In Core, a UI component declaring `system.settings.read` can call
`ignite.read('system.settings.read', 'time_source')`. This key is read-only.
On success, the second result is `0` and the first is a string.

| Value | Time source |
| --- | --- |
| `unset` | The current time is unknown. |
| `checkpoint` | Core restored an approximate time from a saved timestamp. |
| `rtc` | Core obtained the time from the hardware clock. |
| `manual` | The user set the time on the watch. RTC confirmation does not change this source. |
| `companion` | Core accepted a `time_set` request. The RTC write may still be pending or may have failed. |

Reading the time itself requires the separate `time.read` permission. Without
`system.settings.read`, the source query returns `nil, 5` (`permission_denied`).
The watch face chooser's isolated preview returns `nil, 4` (`not_supported`) even with
that permission. Older Core versions may lack this key. Handle read errors separately
from `unset`.

`ignite.schedule(interval_ms) -> error`: 0 disables update, otherwise 1..86400000 for UI,
subject to service model minimum (default 100 ms). `ignite.timer(id,delay_ms,repeat_boolean)
-> error`: IDs 1..8, delay 0 cancels, otherwise up to 86400000 and model minimum. Reusing
an ID replaces that instance's timer. Both require `time.timer.create`.

### Time change events

A successful `time_source` read, including during load, subscribes this UI instance
to `event('time_changed', 0)`. Repeated reads keep one subscription. Core queues the
event when it accepts a manual clock adjustment or a Companion `time_set`, obtains its first valid RTC reading or
successfully changes `utc_offset`, `hour_format`, `date_format` or `week_start`.
Saving an unchanged preference, a rejected request and the later RTC write result
do not trigger an event.

Changes before dispatch produce one callback. Read the latest values in the handler.
Core runs it after input and before the timers and scheduled `update`, within the
same tick budget. It works with `ignite.schedule(0)`, preserves existing deadlines
and grants no user interaction privileges. Regular passage of time still requires
your own refresh schedule.

Suspending or stopping the component clears its subscription and any pending notification.
Read `time_source` again on `resume` to refresh and subscribe. Background services and
the isolated watch face chooser preview receive no such events.

## Power profile and language

Components that require live updates must declare `CapPreferenceEvents` (131072).
This lets a host without the event reject the package before installation. [Device
Info](DEVICE-INFO.md) requests this bit and `CapTouchBounds` (65536).

A foreground Lua component with `app_api:1` can subscribe to each key separately,
including at load time. Declare the corresponding automatic permission with empty
scope. A denied read creates no subscription.

- A successful `ignite.read('system.settings.read', 'power_profile')` tracks the effective power profile.
- An authorized `ignite.read('system.locale.read', 'language_code')` tracks the language code and its availability. If the locale omits the key, the call returns `nil, source_unavailable` and still subscribes. Core notifies the component when the code appears, changes or disappears.

When either subscribed value changes, Core wakes the component even with
`ignite.schedule(0)`. All such changes before dispatch produce one
`event('preferences_changed', 0)`. The event carries no key or value. Read the current
values in the handler and handle a missing language code if the locale was replaced.
A failed write or a switch to a locale with the same code produces no notification.

Input runs first, followed by any `time_changed`, then `preferences_changed`, before
timers and scheduled updates. All share the tick budget. The event preserves deadlines
and grants no user interaction privileges. Suspend and stop clear pending events and
subscriptions. Read the keys again on resume or restart. Background services and
isolated previews receive no notifications. Use a Core build with this event support.

## UI and private storage

| Call | Result | Requirements/limits |
| --- | --- | --- |
| `ignite.value(key,value)` | none | UI; 16 keys; i32 or UTF-8 string <=192 bytes; `${app.key}` |
| `ignite.set(node,property,integer)` | normally none; image returns error | UI index/named ui.id; x/y/w/h/color/visible/image/catalog; first background protected |
| `ignite.catalog(index)` | name,target,error | packages.list; zero-based, bounded |
| `ignite.action(key,value)` | error | UI navigation; current trusted focused user input |
| `ignite.log(text)` | error | UI, first 8 messages, UTF-8 <=128 bytes |
| `ignite.storage_get(key)` / `storage_get(key,default_i32)` | string,error / integer,error | storage.private; numeric default only |
| `ignite.storage_set(key,value)`, `storage_delete(key)` | error | storage.private; i32 or string <=192 bytes |

Image IDs reference owned prepared FLIM resources with `ui.resources`; no device PNG/URL
loading. [Resources](FLIM.md), [input/navigation](SDK.md). Factory actions require actual
factory provenance; `ignite.services` is not third-party management API. Private UI storage
keys are 1..32 `[a-z0-9_]`, not paths: 16 keys/4096-byte file, one successful write per second
globally per Core. Batch writes; not encrypted storage. Update/rollback of the same ID/
publisher retain app kv; uninstall removes it. Services do not get synchronous kv functions.

## Shared state and IPC

| Call | Result | Requirement/limit |
| --- | --- | --- |
| `ignite.ipc.send(component,topic,value)` | error | app.ipc; same package generation; target <=64, topic <=32 bytes |
| `ignite.state.read(key)` | value,revision,error | storage.private; key <=32, 16 keys |
| `ignite.state.commit(expected_revision,writes)` | revision,error | atomic RAM batch 1..8; conflict code16 |
| `ignite.state.flush()` | ticket,error | async; request success is not durable acknowledgement |

Values are boolean, int64, finite double, UTF-8 string <=96 bytes, never Lua references.
Callbacks: `message(sender_component,topic,value)`, `state(revision)`, `persisted(ticket,error)`,
`policy(value)`. Authorization is checked at delivery. Inbox 8; full messages rejected,
state/policy coalesce. Global flush minimum defaults to 60000 ms; install takes priority.
Instance cancellation removes pending flush/results; shared RAM belongs to the package.
[Persistence](BACKGROUND-SERVICES.md).

## Sensors and outputs

| Call | Result | Requirements |
| --- | --- | --- |
| `ignite.sensors.catalog(index)` | metadata,error | 1..16, no sampling |
| `ignite.sensors.read(source,mask,last_known_boolean)` | snapshot,error | exactly three arguments; cache only |
| `ignite.sensors.refresh(source,mask,timeout_ms)` | handle,error | async; 1..60000 ms |
| `ignite.sensors.subscribe(source,mask,interval_ms)` | handle,error | async; source/model bounds |
| `ignite.sensors.unsubscribe(handle)` | error | own refresh/subscription only |
| `ignite.beep(hz,duration_ms)` | error | audio.play; service also audio.background; actual buzzer |
| `ignite.brightness(percent,duration_ms)` | error | UI only; live ui.brightness session grant |

Callback: `sensor(handle,snapshot,error,drops,refresh_finished)`. Source0 selects deterministically.
[Sensor reference](SENSORS.md) owns masks, SI units, identity, status, timestamps, age and axes.
8 subscriptions/8 refresh per instance, hard global 40 each. Revoke stops future delivery,
not values already handed to the application. No hardware means not_supported, never fake values.
OS beep limits 100..10000 Hz, 5-second continuous burst including retunes, command spacing/duty
cycle; this is not playback/haptics. Brightness 5..100%, 1..5000 ms restores system policy.
Backend may be stricter.

Complete compiled examples: [counter](../../examples/counter/project.json),
[sensors](../../examples/sensors/project.json), [UI + service](../../examples/thermometer-service/project.json).
Include their component declarations; copying Lua alone is insufficient. Quickstart covers
build/check/run, trusted scenario grants and Flare installation.
