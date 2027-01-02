# FlinT Spark watchfaces

[Index](INDEX.md) · [Русский](../ru/WATCHFACES.md)

Each of these ten examples installs as a separate Ignite package. You can
update or remove them independently. Other Ignite packages may contain
multiple components. Updating or removing such a package affects all its
components together.

All installed faces appear in the Watch faces app. These Core screenshots
show 10:08 local time on 29 February 2024. The table follows the rows from
left to right. Select a name to open its source.

![Ten watchfaces on a 280×240 display](../watchfaces.png)

| Watchface | What you see |
| --- | --- |
| [Ember](../../examples/face-ember/project.json) | Large dark digits on orange and the FlinT wordmark |
| [Mono](../../examples/face-mono/project.json) | Light background, black digits and a contrasting date strip |
| [Terminal](../../examples/face-terminal/project.json) | Green command-line style date and time |
| [Essential](../../examples/face-essential/project.json) | Just the time on black |
| [Midnight](../../examples/face-midnight/project.json) | Compact digits and a crescent moon on navy |
| [Dusk](../../examples/face-dusk/project.json) | A lakeside sunset above the time and date |
| [Pulse](../../examples/face-pulse/project.json) | Digits with a two-tone shadow |
| [Dashboard](../../examples/face-dashboard/project.json) | Device profile, language code and UTC offset in minutes |
| [FlinT Classic](../../examples/face-classic/project.json) | Ivory hour hand, gold minute hand, orange seconds dot and a digital readout |
| [Orbit](../../examples/face-orbit/project.json) | Peach hour marker on the inner track, turquoise minutes in the middle, pale seconds on the outside |

The moon, sunset and patterns are decorative. All faces use `${time.read}`
for local time in HH:MM format. The Seconds setting applies to the factory
clock. If Core has no time yet, you will see `--:--`. All faces except
Essential use `${time.date}` to show “Sync time in Flare” in place of the
date until time is available. Sync the clock in Flare. If the time is off by
whole hours, check the UTC offset in Settings.

## Install and select

1. Get the `.ignit` file for your chosen face from a compatible SDK build.
   For Ember, use `build/docs-sdk/generated/examples/face-ember/sample.ignit`.
2. Connect the watch to Flare, check compatibility and install the file in
   Ignite Hub. Installation keeps your current choice.
3. Open **Apps → Watch faces** or hold the face for 0.6 seconds.
   On Classic and Orbit, start the hold or the swipe to Apps within the
   rightmost 36 pixels. Swipe left or right in the chooser to browse.
   Tap **Preview** for the full screen, then tap once to return.
4. Tap **Apply** to see the face whenever you return home. Use the top-left
   arrow to cancel. To restore the built-in face, tap **Default**, then **Apply**.

![Selecting Dusk on Spark](chooser.png)

In a client that supports roles, assign `flint.face.ember/main` to the `clock`
role for Ember or `system.clock/main` for the built-in face.
See [gestures and quick settings](UI-LAYOUT.md).

If the watch cannot save a new face, your previous selection stays in effect.
You can retry from the chooser or your client. The watch may restart the
previous app or face, so unsaved changes in that app can be lost.

All ten packages use `ui.render` and `time.read`. Dusk also reads its own
landscape through `ui.resources`. Dashboard uses `system.info`,
`system.locale.read` and `system.settings.read`. Classic and Orbit use `ui.resources` for the dial,
`system.settings.read` for the UTC offset and `time.timer.create` for a one-second
update while running. All these permissions are automatic.

Classic and Orbit require Lua and a 48 KiB internal memory budget. Full-screen
previews of Lua faces capture the time, date and UTC offset when they open.
If you change the offset, reopen the preview to see the new local time.
Apply a face to see the seconds move. The hands and markers follow clock and offset changes on
the next update, within one second when Core ticks on schedule. Until the
time is set, both faces hide their indicators. The other eight faces are
declarative and update once a minute. They also work in SDK builds without Lua.

## Build and preview on a computer

Prepare the [SDK environment](APP-QUICKSTART.md). Run the following commands
from the SDK root on Linux with Python 3 and Pillow.

```sh
mkdir -p temp
export TMPDIR="$PWD/temp"
cmake -S . -B build/docs-sdk -DCMAKE_BUILD_TYPE=Debug
cmake --build build/docs-sdk --target ignite-check watchface_tests clock_chooser_tests --parallel 1
ctest --test-dir build/docs-sdk -R '^(watchfaces|clock_chooser)$' --output-on-failure
```

CMake builds the packages at configure time. The test installs them in a
local Core store and saves frames to `build/docs-sdk/watchface-previews/<name>/`.
Open `gallery.ppm` for the image above, `unset-en.ppm` or `unset-ru.ppm` for the unsynchronized state,
`before.ppm` and `after.ppm` for midnight, and `offset.ppm` for a changed
UTC offset. The frame in `rtc-unavailable.ppm` shows a restart with an
unavailable real-time clock. The test covers the SDK renderer. Check readability on the
physical display separately.
