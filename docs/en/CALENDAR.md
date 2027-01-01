# FlinT Spark Calendar

[Index](INDEX.md) · [Русский](../ru/CALENDAR.md)

Install the `flint.calendar` package through Ignite Hub in Flare and open
**Calendar** from Apps. It opens on the current month.

To add and edit events on the watch, open the built-in [Events](SYSTEM-CALENDAR.md) app.

![Calendar with August 31, 2025 highlighted](../../examples/calendar/en.png)

## Browsing by month

- Tap the left or right arrow to move back or forward one month.
  The year changes automatically. Slide off the button before lifting your
  finger to cancel.
- Tap **Today** or the month heading to return to the current date.
  The button shows the month followed by the day.
- Weeks start on Monday. A shaded background marks Saturday and Sunday.
  The red highlight marks today only in the current month.
- At midnight the highlight moves to the new day. If you are browsing
  another month, it stays on screen. Swipe up from the bottom edge
  to return to the clock.

You can browse Gregorian calendar years 1 through 9999. Calendar does not
show events or reminders. The current Lua API has no calendar event access.

## If the time is unset

![Prompt to synchronize time](../../examples/calendar/en-unset.png)

Sync the time in Flare. While open, Calendar checks every five seconds
and displays the month automatically. If the highlight is a day off,
check the UTC offset in Spark settings. Calendar uses the system clock
and that offset. After a change, tap **Today** for an immediate refresh
or wait up to a minute.

## Building and checking

The installed SDK includes the source project and scenario in
`share/FlintIgniteSDK/examples/calendar/` under the installation prefix.
Lua builds also include the ready-to-run `sample.ignit` package there.

Set up the [SDK with Lua and Pillow](APP-QUICKSTART.md). On Linux, run
these commands from the repository root.

```sh
mkdir -p temp
export TMPDIR="$PWD/temp"
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug --target ignite-check ignite-run calendar_tests --parallel 1
python3 tools/ignite.py build examples/calendar/project.json build/calendar.ignit --validator build/debug/ignite-check
python3 tools/ignite.py run build/calendar.ignit --runner build/debug/ignite-run --scenario examples/calendar/scenario.json --image build/calendar.ppm
python3 tools/ignite.py run build/calendar.ignit --runner build/debug/ignite-run --time 12:34 --locale en --image build/month.ppm
ctest --test-dir build/debug -R '^calendar$' --output-on-failure
```

Choose `build/calendar.ignit` for installation. The CLI scenario shows the
screen before time sync. The second `run` command previews January 2025.
The `calendar` test installs the package in a local Core, sets the clock,
offset and language, sends touch and encoder events and compares 400 years
of month grids with Python's `calendar`. Calendar processes queued month
changes in order and redraws just once on the next scheduled update.
The images above come from the SDK renderer, frames `7.ppm` and `0.ppm` in
`build/debug/calendar-previews/`. Physical touch response and readability
on the display require separate checks.

[Project](../../examples/calendar/project.json) ·
[Logic](../../examples/calendar/main.lua) ·
[Lato subset license](../../examples/calendar/Lato-LICENSE.txt)
