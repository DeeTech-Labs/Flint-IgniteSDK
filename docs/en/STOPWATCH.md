# Stopwatch

[Index](INDEX.md) · [Русский](../ru/STOPWATCH.md) · [Ignite project](../../examples/stopwatch/project.json)

Install `flint.stopwatch` using the [Ignite app guide](APP-QUICKSTART.md).
Open **Stopwatch** in Apps. Choose Russian in system settings before launch for Russian labels. Other locales use English.

![Paused stopwatch in the Spark simulator](stopwatch.png)

1. Tap **Start**. The large digits show minutes and seconds. Hundredths appear on the right, with hours above them after the first hour. The bar fills once a minute.
2. Tap **Lap** at the end of each interval. The row below the bar shows the lap number, the number recorded and the selected lap duration. When an arrow appears, tap the row to cycle through laps. After eight laps the stopwatch keeps running with lap recording disabled.
3. Tap **Pause** to stop timing and **Resume** to continue. Pauses are excluded from both total and lap times.
4. To keep a nonzero result, tap **Save** while paused and wait for **Saved**. The next launch opens that result paused with all its laps. Each save replaces the previous result. If you see **Retry**, wait one second and tap **Save** again. A failed write leaves the result on screen.
5. Tap **Reset** while paused to start over. This discards unsaved changes. The last saved result remains until you save again or uninstall the package.

Buttons act on release. Move your finger off a button to cancel the tap.
Save before returning to the watchface.

## Limits

- Timing stops at 99 hours, 59 minutes and 59.999 seconds. You can then save or reset.
- Stopwatch reads Ignite's monotonic milliseconds and uses the touch release timestamp when valid. It truncates the display to hundredths and requests updates every 40 ms while running. The displayed precision does not guarantee touch accuracy or display refresh rate.
- If Ignite suspends the running instance, resuming includes the time that elapsed on the monotonic clock. There is no background service. Closing the app or rebooting ends the run. A clock read error stops timing at the last known value.

## Check on a computer

With the [prerequisites](APP-QUICKSTART.md) installed, run these Linux commands from the SDK root.

```sh
mkdir -p temp
export TMPDIR="$PWD/temp"
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug --target ignite-run ignite-check stopwatch_tests --parallel 1
ctest --test-dir build/debug -R '^stopwatch$' --output-on-failure
```

Find the package at `build/debug/generated/examples/stopwatch/sample.ignit` and the 280×240 frames under `build/debug/stopwatch-previews/`.
The [CLI scenario](../../examples/stopwatch/scenario.json) uses `press` to start, pause or resume, `hold` for a lap or a paused save, and `rotate` to cycle through laps. A separate [Core test](../../tests/stopwatch.cpp) sends touch coordinates. The [Python test](../../tests/test_stopwatch.py) runs both.
