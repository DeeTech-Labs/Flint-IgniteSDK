# System countdown

[Documentation](INDEX.md) · [Русский](../ru/SYSTEM-TIMER.md) · [Alarms](ALARMS.md)

Open **Apps → Countdown**. One countdown can run at a time. You can return to the watch face or use another app while the timer runs.

Countdown comes with Lua-enabled firmware. The optional [Timer example](TIMER.md) works independently and counts down only while open.

![Duration selection and quick intervals](timer-ready.png)

- Tap **1 min**, **5 min** or **15 min** to start immediately.
- For a custom interval, tap **Edit**. The three columns adjust hours, minutes and seconds. Tap “+” or “–” for one step or hold to repeat. Choose from **00:00:01** through **23:59:59**.
- Tap **Done**, then **Start**. The back arrow discards unsaved edits. **Start** uses the displayed duration.

![Remaining time and original interval](timer-running.png)

**Pause** keeps the exact remaining time even if you close the app. **Resume** continues the countdown. **Reset** cancels a running or paused countdown and restores its original duration. The display rounds remaining time up to whole seconds. Core tracks milliseconds.

## When time runs out

![System alert with Repeat and Stop](timer-ring.png)

**Repeat** immediately starts another full interval. **Stop** dismisses the alert and returns to the open app. The alert stops automatically after 30 seconds. **Silent** indicates that audio is muted or unavailable.

If an [alarm](ALARMS.md) and the timer finish together, the alarm appears first. Stopping or snoozing it reveals the timer alert. If an alarm interrupts an active timer alert, the timer alert resumes for its remaining time. Pairing and package operations keep input priority.

## Core integration

Core uses the platform monotonic clock. Clock synchronization, UTC offset changes and an unavailable RTC do not affect the countdown. State lives in RAM until Core restarts. After reboot the timer is idle with a five-minute default.

Rebuild consumers with the updated Core header and factory packages, including `system.timer` and `system.status`. Explicit source lists need `src/core_timer.cpp` and `src/core_alarms.cpp`. Only the factory editor can control the timer. No protocol methods are added.

Drive `Core::tick()` according to `Core::nextWake()`. In the background the timer contributes its deadline without polling every second. On the owner thread, `Core::alarmRinging()` indicates an active timer or alarm alert. The alert uses `Platform::system_ui` and short `Platform::beep` pulses. Hardware wake and monotonic timekeeping during sleep depend on the platform.

Run `ctest --test-dir build/debug -R '^system_timer$'` to exercise simulated time and compare 280×240 frames against the illustrations above.

The version 2 factory package `system.timer` publishes hours, minutes and seconds separately into one text field. The `calendar_timer_budget` host test loads the package and advances the countdown every second in English and Russian with a 31 KiB Lua heap. In a Linux run with the standard 32 KiB limit, the only emergency garbage collection during a 23:59:59 countdown occurred at startup.
