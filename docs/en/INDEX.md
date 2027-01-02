# FlinT Ecosystem documentation

[Canonical Russian index](../ru/README.md) · [IgniteSDK](../../README.md).

[Spark screens, gestures and layout](UI-LAYOUT.md) covers navigation, settings, services, rounded corners and text placement.

[Alarms](ALARMS.md) covers local schedules, weekdays, snooze and system alerts.

[Countdown](SYSTEM-TIMER.md) runs across apps and can repeat on demand.

[Calendar example](CALENDAR.md) covers month navigation, today’s date and time synchronization.

[Events](SYSTEM-CALENDAR.md) lets you keep up to 16 events on the watch.

SDK owns shared API/permission/format documentation; OS owns firmware and hardware,
Flare owns desktop workflows. Cross-repository links are checked against local
checkouts; that does not assert that the new pages have been published on GitHub.

| Audience | Start | Continue | Success check |
| --- | --- | --- | --- |
| Device user | [Daily operations](https://github.com/DeeTech-Labs/Flint-Flare/blob/main/docs/en/USER-GUIDE.md) | [OS recovery](https://github.com/DeeTech-Labs/FlinT-OS/blob/main/docs/en/getting-started/device-use.md) | Compatible connection, installed package, confirmed grants |
| Ignite developer | [First app](APP-QUICKSTART.md) | [Lua API](LUA-API.md), [sensors](SENSORS.md), [services](BACKGROUND-SERVICES.md) | Validator and scenarios exit 0 |
| OS/hardware developer | [Build OS](https://github.com/DeeTech-Labs/FlinT-OS/blob/main/docs/en/getting-started/building.md) | [Add a module](https://github.com/DeeTech-Labs/FlinT-OS/blob/main/docs/en/development/extending.md), [SDK boundaries](PLATFORM-GUIDE.md) | Host/tooling tests and ESP32-S3 build; physical checks separately |
| Flare developer | [Build](https://github.com/DeeTech-Labs/Flint-Flare/blob/main/docs/en/BUILD.md) | [Extend Flare](https://github.com/DeeTech-Labs/Flint-Flare/blob/main/docs/en/DEVELOPMENT.md) | CTest, QML smoke and relevant session tests |
| Contributor | [Contributing](CONTRIBUTING.md) | Select a project and a focused check set | Diff, changelog, RU/EN and reproducible evidence |

## Getting started

1. Follow [Your first Ignite application](APP-QUICKSTART.md) to set up the tools.
2. Build [Hello World](HELLO-WORLD.md) and change the greeting. This example runs without Lua.
3. With Lua enabled, try [Ignite Steps](MULTI-SCREEN.md) to open a detail screen and return to the selected row.
4. Compare your frames with the [Counter, Icons and Text Layout](VISUAL-EXAMPLES.md) previews. Icons runs without Lua.

## Task guides

[Images and icons](FLIM.md), [Spark watchfaces](WATCHFACES.md), [Spark Calculator](CALCULATOR.md),
[stopwatch](STOPWATCH.md), [World Clock](WORLD-CLOCK.md), [Notes](NOTES.md), [Device Info](DEVICE-INFO.md),
[sensor access](SENSORS.md), [UI + service](BACKGROUND-SERVICES.md), [PC Monitor](PC-MONITOR.md).
See the [Timer example](TIMER.md) for foreground intervals and automatic repeat.
References: [Lua](LUA-API.md), [generated registry](REGISTRY.md), [tools](SDK.md).
Explanations: [architecture/formats](ARCHITECTURE.md), [Companion Demand](COMPANION.md),
[platform extension](PLATFORM-GUIDE.md), [licensing](LICENSING.md), [FLIM measurements](FLIM-BENCHMARK.md).

Contract `0x20261115` requires FLM3 manifests and FLIM v2; nominal API/package/Companion
version 1 alone is insufficient. Rebuild packages targeting earlier contracts.
Incompatible installed data is retained. See the [FlinT Spark](https://github.com/DeeTech-Labs/FlinT-OS/blob/main/docs/en/hardware/spark.md) profile and
[Flare compatibility](COMPANION.md). Check current draw, DMA, stack usage,
flash durability under power loss and USB/BLE latency on the device.
