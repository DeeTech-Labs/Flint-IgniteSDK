# Events on FlinT Spark

[Documentation](INDEX.md) · [Русский](../ru/SYSTEM-CALENDAR.md) · [Alarms](ALARMS.md)

Open **Apps → Events**. Look for the notebook icon. The optional [Calendar example](CALENDAR.md) has its own row with a check mark.

In Settings, choose Monday (the default) or Sunday as the first day of the week. Saturday and Sunday headings use the accent colour in either layout. Today has a highlight and an underline. A dot beside a date means it has events.

![February with an event on the 29th](calendar-marked.png)

- Swipe left for the next month or right for the previous one. The arrows beside the month do the same.
- Tap the month title to return to today. Tap a date to see its events in time order. The back arrow returns to that month.
- If **Set time first** appears, synchronize the watch clock. If the clock is unavailable but events are saved, the calendar opens a month containing an event. Today stays unmarked until the clock is set.

## Add or change an event

![Events for the selected day](calendar-agenda.png)

The agenda and editor use the date and hour formats selected in Settings. For example, 31 March 2025 can appear as **31.03.2025**, **03/31/2025** or **2025-03-31**. In 12-hour mode, midnight is **12:00 AM** and noon is **12:00 PM**. Changing these settings in Flare updates the open agenda or editor immediately. The selected day, saved events and any text or time you are editing stay intact. Changing the first weekday rearranges the month you are viewing.

1. Tap **+ Add event**. A new event starts at **09:00**. Use the left “+” and “–” for hours and the right pair for minutes. Hold to repeat.
2. Tap the title to replace it. Enter up to eight characters. The watch language selects the alphabet. **→** cycles through letters, digits and a hyphen. **←** erases the last character. Tap **Done** to return to the editor.
3. Tap **Save**. The back arrow in the editor discards changes. To change a saved event, tap its row. To remove it, tap **Delete** and confirm.

On the confirmation screen, sliding off **Delete** cancels the press even if you slide back before lifting your finger. Tap again to delete the event.

![Event editor](calendar-edit.png)
![On-watch keyboard](calendar-keys.png)

The watch stores up to **16 events**, with up to **three per date**. If **Full** appears, delete an event on that date or free a slot on another date if the entire calendar is full. If **Wait 1 second** appears, wait and tap **Save** or **Delete** again. A failed write leaves the previous record intact. If **Read failed** appears, the calendar blocks editing to protect the stored data.

Events survive a restart and keep their local date and time when the UTC offset changes. They stay on this watch and have no alerts or external synchronization. Use [Alarms](ALARMS.md) for an audible reminder.

## Integration

Events requires Lua. Rebuild Core together with version 4 of the factory package `system.calendar`. Only the month view appears in Apps. The selected date and unsaved draft pass between views in memory. Each event occupies one entry in the private FKV1 file. Saving writes its local date, time and title together. The watch checks the file checksum before reading the events. The calendar covers January 1970 through December 2100. It adds no protocol methods.

The month view sets one timer for local midnight or the end of the supported UTC range, whichever comes first. It recalculates the deadline on time synchronization, offset changes and resume. When time is unavailable, the calendar waits for Core to notify it. If the date changes during a touch, the highlight updates when the gesture ends.

Run `ctest --test-dir build/debug -R '^system_calendar$'` to exercise simulated time, touch input and storage and compare 280×240 frames with both language editions of this guide.
