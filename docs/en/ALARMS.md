# Alarms

[Documentation](INDEX.md) · [Русский](../ru/ALARMS.md)

Open **Apps → Alarms**. Core stores up to three alarms. After saving, you can return to the watch face or open another app.

![Alarm editor with Monday and Wednesday selected](alarms-edit.png)

1. Tap **+ Add** or a time in the list. The left buttons adjust hours and the right buttons adjust minutes in 24-hour format.
2. Leave the weekdays blank for a one-time alarm, or select days to repeat. Tap **Save** to enable the next matching time strictly after the current minute.
3. Tap **On** to pause the schedule and **Off** to enable it again. To remove an alarm, tap the time and choose **Delete**. The back arrow discards unsaved edits.

![Alarm with snooze and stop controls](alarms-ring.png)

**Snooze 5m** schedules another alert five minutes from the tap. **Stop** ends the alert. It stops automatically after 30 seconds. Simultaneous alarms share one alert and the choice applies to the whole group. A one-time alarm switches off when it fires. A repeating alarm keeps its next scheduled day. Editing, disabling or deleting an alarm cancels its snooze.

## Time and troubleshooting

- If **Set time first** appears, set the time manually or sync the watch through Companion. A valid RTC reading at startup also enables alarms. A saved timestamp alone is insufficient. You can still disable or delete an alarm.
- **Silent** indicates muted or unavailable audio. A failed snooze leaves the alert active until stopped or timed out.
- A failed write leaves the previous schedule intact. If Core cannot save the next occurrence, it retries after five seconds. It can only alert within the due minute. On a read error Core preserves the file and blocks edits until storage is restored and Core restarts.

## Clock and time zone changes

Alarms follow local time. Core recalculates the next date after a UTC offset change, a manual clock adjustment or a trusted clock reading at startup. Snoozes use UTC, so changing the offset leaves the snooze deadline unchanged.

- Set an alarm for 07:00 at 08:00 on Monday, then change UTC+3 to UTC+1. Local time becomes 06:00. A pending one-time alarm or a schedule including Monday will ring at 07:00 that same Monday.
- A pending **one-time** alarm follows the next local occurrence after a backward correction, including correction of a future year entered by mistake. Jumping forward beyond the scheduled minute switches the alarm off to prevent a late alert. If the clock jumped far ahead by mistake, check the entry and enable it again.
- A **repeating** alarm selects the next matching weekday. It can ring from second 00 through 59 of the scheduled minute. Missed alerts do not accumulate. Correcting a wrong year restores scheduling in the correct year.
- Core remembers processed dates across backward adjustments and restarts. Saving during the scheduled minute skips that minute. Saving or re-enabling starts a new schedule with a fresh history.

## Integration

Rebuild consumers with the updated Core header and factory packages from `system/`, including `system.alarms` and `system.status`. Add `src/core_alarms.cpp` and `src/core_timer.cpp` to explicit source lists. The Lua editor requires a factory package. Scheduling runs inside Core and adds no protocol methods.

Drive `Core::tick()` according to `Core::nextWake()`. The display adapter can check `Core::alarmRinging()` on the owner thread. Hardware wake depends on the platform. The alert screen requires `Platform::system_ui`. Pairing and package operations keep input priority. When unmuted, Core requests a 1760 Hz tone through `Platform::beep` for up to 180 ms every 1.5 seconds.

Set `Platform::rtc_wakes_core = true` if the RTC adapter signals successful reads.
Publish a valid time through `rtc_read` before waking the Core owner thread to call
`tick()`. Do this for the first valid sample and after recovery from an error,
even while the display is off. A notification that arrives before the thread
starts waiting must remain pending until handled.

Core checks the RTC on startup and on each `tick()` until it accepts a valid
reading, a manual adjustment or a Companion sync. With the flag enabled, alarms schedule no
extra polls while waiting for the RTC. The flag defaults to false. When
`rtc_read` is available and an alarm is armed or snoozed, the default behavior
schedules another check after one second. The first valid reading triggers
schedule evaluation in the same `tick()`.

The 152-byte `alarms.bin` file in the Core storage root carries an `FLA2` marker and CRC32. Core validates length, checksum and fields at startup. Before alerting, it atomically replaces the file with the occurrence consumed to prevent replay after restart. Diagnostics report `alarm_storage_error` and `alarm_audio_error`. Run `ctest --test-dir build/debug -R '^alarms$'` for simulated time and 280×240 frames.

Core stores the pending date separately from processed dates. Each alarm holds eight ranges. Consecutive scheduled days, even for weekly alarms, share a single range. On the ninth disjoint range, replay protection drops the least recently updated range.

The development build using `FLA1` did not record separate history. To upgrade such a test installation, record the schedules, stop Core and move the old `alarms.bin` to a backup location. Recreate the alarms after startup. Core preserves unrecognized storage formats without overwriting them.
