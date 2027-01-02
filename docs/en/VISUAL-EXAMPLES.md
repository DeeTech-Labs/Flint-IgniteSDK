# Six Spark examples

[Index](INDEX.md) · [Русский](../ru/VISUAL-EXAMPLES.md) · [SDK](SDK.md)

Copy the example directories you want to run from `<prefix>/share/FlintIgniteSDK/examples/` into one writable folder. Keep the PNG assets and scenarios with their projects. Open a terminal in that folder. Add `<prefix>/bin` to PATH or replace `ignite` with `python "C:\SDK\bin\ignite"` in PowerShell, using your installation path.

## Icons

This example runs without Lua. From left to right, the screen shows an indexed image (INDEX8), an A4 mask tinted with the theme accent and an RGB565+A8 image. Match resource IDs 100, 101 and 103 in the [project](../../examples/icons/project.json) to the three image nodes.

```sh
ignite build icons/project.json icons.ignit
ignite run icons.ignit --image icons.ppm
```

![Three FLIM images on one screen](icons-example.png)

## Counter

Use a Lua-enabled build. The [scenario](../../examples/counter/scenario.json) presses the button twice, waits for the save retry and reboots the simulator. The final frame shows `Count: 2` and `Restored`. Compare the `press` and `timer` handlers in [main.lua](../../examples/counter/main.lua).

```sh
ignite build counter/project.json counter.ignit
ignite run counter.ignit --scenario counter/scenario.json --image counter.ppm
```

![Counter after reboot](counter.png)

## Text Layout

Use a Lua-enabled build. Two presses in the [scenario](../../examples/text-layout/scenario.json) switch to a short message and back. The top box wraps words, the middle line ends in an ellipsis and the bottom box wraps a string without spaces across three lines and ends it with an ellipsis. Compare the `overflow` settings in the [project](../../examples/text-layout/project.json).

```sh
ignite build text-layout/project.json text-layout.ignit
ignite run text-layout.ignit --scenario text-layout/scenario.json --image text-layout.ppm
```

![Wrapping and ellipsis](text-layout.png)

## Sensors

[Sensors](../../examples/sensors/project.json) requires Lua. Before the first sample, the screen shows `unavailable` and `Waiting for reading`. The [scenario](../../examples/sensors/scenario.json) grants temperature access. The first simulated sample gives 23.5 °C and `OK (0)`.

A button press reads the latest available sample from the cache. After revocation, the read returns `Permission denied (5)`. The `Last reading (°C)` heading identifies the last successful reading. It survives read and subscription errors, including `Unavailable (7)` when the source fails. The scenario checks 23.5 immediately after denial and five seconds later. `Drops: 0` means no notifications were lost.

Version 3 resumes automatic readings when access returns, even if both permission changes happen between updates. Each notification postpones the next check for six seconds (the five-second sample interval plus one second for delivery). After silence, the app cancels the old subscription or accepts that its handle has expired, then requests a new one. If access is denied, it retries once a second. In the installed SDK test the next simulated reading is 31.5 °C with `OK (0)`, without a button press or restart.

```sh
ignite build sensors/project.json sensors.ignit
ignite run sensors.ignit --component main --scenario sensors/scenario.json --image sensors.ppm
```

![Temperature and error code after revocation](sensors.png)

## Thermometer Service

Use a Lua build to run the [app](../../examples/thermometer-service/main.lua) with its [scenario](../../examples/thermometer-service/scenario.json). The `main` component displays shared package data. The background [worker](../../examples/thermometer-service/service.lua) records temperature and humidity in shared state and keeps running while the app is suspended. The scenario checks that startup fails without permission, grants access and starts the service. After temperature access is revoked, the screen retains the last readings of 23.5 °C and 45% with `permission denied`. The scenario stops the service at the end.

```sh
ignite build thermometer-service/project.json thermometer-service.ignit
ignite run thermometer-service.ignit --component main --scenario thermometer-service/scenario.json --image thermometer-service.ppm
```

![Last readings and permission denial](thermometer-service.png)

## PC Monitor

The [project](../../examples/pc-monitor/project.json) runs without Lua. The offline simulator receives no Companion data, so the screen shows a dash below the title. These commands use only the local renderer. See the [PC Monitor guide](PC-MONITOR.md) for the permissions required to share CPU and RAM metrics.

```sh
ignite build pc-monitor/project.json pc-monitor.ignit
ignite run pc-monitor.ignit --component main --image pc-monitor.ppm
```

![PC Monitor without Companion data](pc-monitor.png)

Open the PPM files in an image viewer. Each scenario run uses fresh temporary storage.
