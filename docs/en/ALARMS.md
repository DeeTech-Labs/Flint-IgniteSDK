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

- If **Set time first** appears, check clock synchronization. After startup Core needs a valid RTC reading or a successful time sync. A saved timestamp alone is insufficient. You can still disable or delete an alarm.
- Schedules use local time and the configured UTC offset. Check the offset in settings when changing time zones. Snoozes use UTC. Moving the clock forward beyond the due minute skips that alert. Moving it back to an already processed date and minute does not repeat it.
- **Silent** indicates muted or unavailable audio. A failed snooze leaves the alert active until stopped or timed out.
- A failed write leaves the previous schedule intact. If Core cannot save the next occurrence, it retries after five seconds. It can only alert within the due minute. On a read error Core preserves the file and blocks edits until storage is restored and Core restarts.

## Integration

Rebuild consumers with the updated Core header and factory packages from `system/`, including `system.alarms` and `system.status`. Add `src/core_alarms.cpp` to explicit source lists. The Lua editor requires a factory package. Scheduling runs inside Core and adds no protocol methods.

Drive `Core::tick()` according to `Core::nextWake()`. The display adapter can check `Core::alarmRinging()` on the owner thread. Hardware wake depends on the platform. The alert screen requires `Platform::system_ui`. Pairing and package operations keep input priority. When unmuted, Core requests a 1760 Hz tone through `Platform::beep` for up to 180 ms every 1.5 seconds.

The 56-byte `alarms.bin` file in the Core storage root carries an `FLA1` marker and CRC32. Core validates length, checksum and fields at startup. Before alerting, it atomically replaces the file with the occurrence consumed to prevent replay after restart. Diagnostics report `alarm_storage_error` and `alarm_audio_error`. Run `ctest --test-dir build/debug -R '^alarms$'` for simulated time and 280×240 frames.
