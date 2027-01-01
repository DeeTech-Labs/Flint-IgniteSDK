# Timer for FlinT Spark

[Index](INDEX.md) · [Русский](../ru/TIMER.md) · [Source](../../examples/timer/project.json)

For a countdown that continues across apps, open [Countdown](SYSTEM-TIMER.md). This example runs independently.

**Keep Timer open until the countdown ends.** Returning to the watchface,
opening another app or restarting the watch ends the countdown. A fresh
launch starts with five minutes selected and repeat off.

![Setting, running and completing a 01:29 interval](timer.png)

## Using Timer

1. Install `timer/sample.ignit` from a compatible SDK build through Ignite Hub
   in Flare. Open **Timer** in Apps.
2. Choose 30 seconds or 1, 5 or 15 minutes. For a custom interval, tap the
   minutes or seconds. The underline marks the selected unit. Use
   the minus and plus buttons to adjust the duration from 00:01 to 99:59.
   At either limit the corresponding button turns gray and ignores taps.
3. For a series of equal intervals, turn on **Repeat** at the top right.
   A switch with the knob on the right means the next interval starts automatically. Switch
   repeat off to stop at the end of the current interval.
4. Tap **Start**. The bar shows the fraction of time remaining.
   **Pause** retains the remaining milliseconds. Tap **Resume** to continue.
5. For a single countdown, wait for “Time's up” and 00:00. Tap **Again**
   to run the same interval. **Reset** returns to editing the selected duration.
   In the editor, **Reset** restores five minutes and turns repeat off.

Slide off a button before releasing to cancel a tap. If encoder events are
available, rotate to move focus and press and release to confirm. The editor
initially focuses Start.

## Time and sound

At the end of an interval Timer requests one 1600 Hz tone lasting 300 ms.
If the request fails or audio hardware is unavailable, Timer shows “No sound”.
An accepted request does not guarantee an audible tone. Check the system
sound settings. If the time source or scheduler fails, Timer shows “Error”.
Check the device and restart the countdown.

[Timer's logic](../../examples/timer/main.lua) uses monotonic milliseconds.
Changing the wall clock or syncing the date does not affect the countdown.
The display rounds remaining seconds up. If the system suspends and resumes
the same instance, Timer accounts for elapsed monotonic time on resume.
After multiple missed intervals it requests one tone and retains the original
repeat schedule.

The package contains one component, `flint.timer/main`. Running after leaving
the screen would require a separate [service](BACKGROUND-SERVICES.md),
service startup and grants for background execution and audio. Timer does
not launch a service, save countdown state to disk or set a system alarm.

## Build and check

The installed SDK includes the source project and scenario in
`share/FlintIgniteSDK/examples/timer/` under the installation prefix.
Lua builds also include the ready-to-run `sample.ignit` package there.

Prepare the [SDK environment](APP-QUICKSTART.md) with Lua. Run these commands
from the SDK root on Linux.

```sh
mkdir -p temp
export TMPDIR="$PWD/temp"
cmake -S . -B build/docs-sdk -DCMAKE_BUILD_TYPE=Debug
cmake --build build/docs-sdk --target ignite-check ignite-run timer_tests --parallel 1
ctest --test-dir build/docs-sdk -R '^timer$' --output-on-failure
```

The package is in `build/docs-sdk/generated/examples/timer/sample.ignit`.
The test runs the [CLI scenario](../../examples/timer/scenario.json) and
checks touch events through Core. Find the 280×240 frames in
`build/docs-sdk/timer-previews/`.

The declared budget is 48 KiB internal memory, zero external bytes and
4096 instructions per tick. Lua gets at most 32 KiB. Periodic updates stop
while editing, paused or finished. The automatic permissions are `ui.render`,
`input.focused`, `system.locale.read`, `time.monotonic`, `time.timer.create`
and `audio.play`. Host tests do not measure device memory or sound volume.
