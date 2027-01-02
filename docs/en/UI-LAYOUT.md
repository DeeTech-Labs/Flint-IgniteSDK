# Text and layout

[Index](INDEX.md) · [Canonical Russian](../ru/UI-LAYOUT.md)

## FlinT Spark system screens

The **280×240** active area measures 32.63×27.97 mm. The Spark drawing specifies
four **R5 mm ≈ 43 px** corners. R7 describes the outer contour. Core and the
display driver use a full rectangular RGB565 frame. The background extends to
the edge. Apply the mask only in the viewer or when preparing the overview.

The [36-frame native-resolution overview](../spark-ui.png) covers system screens,
four apps, extreme values, pressed states and eight watchfaces. Open the PNG at
100% to inspect pixels. For a physical size check, print with the PNG density
(about 218 ppi) and turn off fit-to-page scaling. Each screen should measure
32.63 mm across.

### Geometry and states

Coordinates start at the top left. The intervals below exclude their right
and bottom endpoints.

| Control | Artwork | Touch |
| --- | --- | --- |
| Back in [Services](../../system/services.json), [Alarms](../../system/alarms.json), [Countdown](SYSTEM-TIMER.md), [Events](SYSTEM-CALENDAR.md) and the watchface chooser | 38×38 circle at (14, 10), 16×16 chevron at (25, 21) | x ∈ [0, 58), y ∈ [0, 56) |
| [Settings](../../system/settings.json) and Power | Five 252×40 cards at x = 14, y = 10 + 45 × zero-based row index | x ∈ [14, 266), y ∈ [8, 232). Rows are 45 px apart. The last target is 44 px tall. |
| Close quick settings | Same circle with an upward chevron | x ∈ [0, 58), y ∈ [0, 56) |
| [Apps](../../system/launcher.json) | Four 56 px rows. Icons are 48×48 at x = 24. Labels start at x = 84 and fit in 164 px | x ∈ [8, 272), y ∈ [8, 232). Exclude the visible indicator at x ∈ [269, 272), y ∈ [43, 197) |
| Equal action pair, e.g. Stopwatch | Two 124 px buttons at x = 12 and 144 | The gap [136, 144) triggers neither action |

- Leave **3 px** clearance at each corner. Measure x and y from the outer edges
  of the pixel square to the nearest screen edges. When both are below 43,
  require `(43 − x)² + (43 − y)² ≤ 40²`. At x = 12 the last safe row at the
  bottom is y = 221. Check each horizontal position separately. Include
  antialiased edges of letters, icons and button surfaces in the raster check.
- Start the title beside a chevron at x = 63 with a baseline at y = 35.
  Use built-in Body (0) for labels and TimeLarge (1) or TimeCompact (2) for time.
  Calendar and Calculator use their own Lato atlases for the dense grid and
  math symbols. Check both RU and EN at the same size.
- Use `theme.text` and `theme.surface` cards on `theme.background`. Primary actions
  pair `theme.accent` with background-colored text. While held, use `theme.pressed`
  with `theme.text`. Mark unavailable commands with `theme.muted` and exclude
  them from selection. Keep a label, switch position or unit underline alongside
  the color cue. Watchfaces retain their own palettes.
- Check hits separately from the artwork. Commit on release in the same zone.
  Test sliding onto an adjacent button and cancelling a contact. Core recognizes
  quick settings from y < 28 on a watchface and Home from y ≥ 212 in an app. In Apps the Home band starts at y = 232.
  Keep button centers above the bottom band. Test a short tap and a swipe
  separately. Press feedback needs no additional timers.

### Colour in Ignite packages

Authors choose which elements use the colour provider. Core resolves six
semantic roles when preparing a scene. Literal RGB565 colours remain unchanged
unless they coincide with the reserved role values (`0xfff9` through `0xfffe`).
Check ink against the actual supporting surface. For example, default white
digits can disappear on a light background.

The stock Calendar outlines today and groups weekend columns on a shared
surface. Calculator underlines the pending operation while the user enters
the second number. Explain errors in words. Time, selection and saved data
should remain legible when the accent changes.

The [Core state comparison](controls.png) shows the stock palette in rows one
and three. Each row below repeats those screens with a test colour provider.
This provider is confined to tests. The checks compare opaque ink and fill
pixels in selected regions after RGB565 conversion, targeting a contrast ratio
of 4.5 to 1 for these pairs. Authors remain free to choose their palettes.
Inspect antialiasing and thin strokes visually as well.

### App details

In Apps, hold a stationary row for at least 600 ms and lift your finger to see
the same localized label as in the list, origin, package ID, component ID, publisher and numeric version.
If the name contains only spaces or unsupported characters, the label uses the package ID.
Two apps in one package share the publisher and version. The line starting with
`/` identifies the selected component. Long labels end in an ellipsis.

Check the full package ID on the confirmation screen. If it exceeds 240 px,
it takes the place of the app name and spans up to four lines. Line breaks
add no characters to the ID. The card and result shorten long IDs in the
middle to keep both ends visible.

Swipe right or tap the back arrow to return to the same rows. Swipe up from the
bottom edge to go Home. Scrolling, leaving the row or losing focus cancels the
hold. Focus loss before the next Core tick also cancels a queued release.
After focus returns, hold the row again. A catalog change dismisses the card so a replacement package cannot inherit it.

For an installed user app, tap **Remove package** and review the package ID.
**Remove** deletes every component, including other apps, faces, services and
their data. It also clears the package's permissions and role selections.
Factory apps have no removal button. Tapping the original button position
again cancels. Moving off a button cancels the tap even if you move back.

PWR closes the card, confirmation or result without launching the selected row.
**Close** returns to Apps. If removal fails, the package remains installed.
If the package was removed but cleanup was interrupted, restart to resume cleanup.

A tap or hold beside the scroll indicator works even when several moves arrive
together. Entering the visible indicator or leaving the row cancels selection
even if the finger returns. Dragging the list still works.

The factory Launcher v9 uses `CapTouchBounds` and declarative widgets for
details, confirmation and results. The `remove-confirm` widget defines the
positions for each ID length. Core leaves unused fields empty.
Ship Core and the factory package together with
`Platform::system_ui` enabled. Supply monotonic millisecond timestamps for
both touch events. The launcher checks elapsed time on release without a timer.

### Launcher icons

[Core launcher captures](icons.png) show the same ten entries in both Ignite
icon modes. The top row uses `themed` with A4 masks in `theme.accent`. The
bottom row uses `normal` with INDEX8 artwork. The first two columns show the six
system apps before and after scrolling by two rows. The right column shows the four
installed apps. Storage determines row order. Authors supply app names in
the manifest. If Body renders only replacement glyphs or spaces, Apps shows the
package ID. Mixed names and literal question marks are preserved. Long labels
end in an ellipsis. Tapping a row still opens the original component by its
full identifier. [Watch faces](../../system/watchfaces.json) uses the clock icon
and lists all ten installed watch faces.

The stock set uses 48×48 px canvases. Each 46×46 px tile has a 14 px radius
and a 1 px inset. The main strokes are 3 px wide with round caps. Bells
identify Alarms, a top button identifies Stopwatch and a circular arrow marks
Countdown. The optional Timer example uses an hourglass. The notebook opens
Events. The calendar with a check mark opens the Calendar example.

The source repository keeps editable SVGs beside the PNGs. Export the entire
canvas for the colour image. For the mask, hide `tile` and export `symbol` on
a transparent background without trimming the canvas. Inspect the openings at
100% scale. Ordinary SDK builds only need the prepared PNGs. See [FLIM](FLIM.md)
for formats and selection rules.

### Spark Settings

The first screen has five rows. Display, Date & time and Power open sections.
Bluetooth and Language switch directly. Swipe right at least 48 px to return
to the same five rows. Swipe right again to return to the watch face.
Swipe up from the bottom edge to go straight to the watch face.
Leaving a button cancels the tap even if your finger returns.

Display has four cards for brightness, screen timeout, seconds and animations.
“Animations · On” means you allow animations. If your current power profile
temporarily disables them, “Paused by profile” appears below the setting.
You can still change your preference.

![Display with animations paused by the power profile](display.png)

### Brightness

Open Settings → Display → Brightness. Current shows the level confirmed by
the driver. Manual brightness shows the saved value. For example, with 80%
saved, Economy caps the display at 40%. Switching profiles applies the saved
level within the new limit.

![Brightness limited by the power profile](brightness.png)

- Tap − or + to adjust by five percentage points within 5–100%.
  The watch saves once on release. Holding a button does not repeat the action.
- Turn on Auto brightness to use the ambient light sensor. The − and +
  buttons under **Without sensor data** now set the fallback brightness
  (50% by default). The watch keeps your manual level separately.
  You can still turn automatic mode off if the sensor disappears.
- After wake, the watch waits up to one second for a fresh reading.
  If none arrives, it shows **Fallback** and gradually adjusts brightness
  within the profile limit. For example, Night caps a 55% fallback at 10%.
  Automatic adjustment resumes with the next valid reading.
- If saving fails, the previous value stays in effect. A dash replaces the
  current level if the driver fails to confirm brightness.
- Swipe right to return to Display. Swipe up from the bottom edge for the
  watch face.

![Night limits the 55% fallback to an actual brightness of 10%](brightness-fallback.png)

### Spark power profiles

Open Settings and tap **Power**. The arrow beside a name marks the active
profile. Tap and release on a row to select it. Swipe right to return
to the other settings.

To leave **Watch only**, swipe down from the top of the watch face to open
Quick settings and tap **Exit**. The watch immediately switches to
**Balanced**. Tap **Economy** beside Exit to switch directly to Economy.
For the remaining profiles, open Settings, tap **Power**
and select the profile.

![Settings and the selected Watch only profile](power-profiles.png)

| Profile | What changes |
| --- | --- |
| Balanced | The default. Uses your brightness, sound and motion settings. |
| Performance | System animations run more smoothly when you allow motion. |
| Economy | Caps brightness at 40%, simplifies system animations and pauses background services. |
| Watch only | Caps brightness at 20%, hides watchface seconds, restricts app launches and pauses background services. |
| Night | Caps brightness at 10%, pauses background services and silences app sounds. Built-in alarms and the timer can still sound. |

Profiles preserve personal settings. For example, if you set brightness to
25%, Economy keeps it at 25% and Night limits it to 10%.

### Time and date formats

In Settings, tap **Date & time**. Tap one of the three rows listed below to cycle through its values.
Settings saves the selection immediately. Swipe right to return to the
other settings.

| Row | Choices in order |
| --- | --- |
| Clock format | 24-hour (default), 12-hour |
| Date | 31.12.2026 (default), 12/31/2026, 2026-12-31 |
| Start of week | Monday (default), Sunday |

The Date row shows an example of the selected format. At the bottom,
Last sync shows the date of the last confirmed Companion sync in the selected
format. Changing the UTC offset can change the displayed calendar date even
though the sync instant stays the same. A dash means the date is unknown.
Adjust the UTC offset in the first row. To show seconds, open Display.

![The Formats screen with a 12-hour clock and a Sunday week start](formats.png)

When the watch starts from a saved time checkpoint, the built-in face shows
“Time approximate”. The warning clears as soon as Core accepts a new UTC time
set manually or through Companion, even without confirmation from the
real-time clock (RTC). If the time is unknown, the watch prompts you to set
it in Flare.

![Approximate time with seconds and AM](clock-approximate.png)

### Setting the date and time manually

In Date & time, tap **Set manually**. Select a field and use − and + to adjust
it. The selected field is underlined and its name appears between the buttons.
In 12-hour mode, select AM or PM as well. 12 AM is midnight and 12 PM is noon.

If the clock is unset, the editor starts with a draft of 1 January 2026,
00:00 local time. Check the year and date before applying the draft.

![Minute selected](manual-time.png)
![Reviewing the local date and time before saving](manual-confirm.png)

Tap **Next** to review. Seconds will start at 00. A manual adjustment keeps
the UTC offset and Companion sync history intact. Tap **Set time** to save.
Tap **Edit** or swipe right to return to the draft. **Cancel** on either screen
or a right swipe from the editor discards the draft. Losing focus before
confirmation also discards it.

If saving fails before the change takes effect, edit the draft or retry.
Retry is unavailable while writing to the real-time clock (RTC).
“Time set” and “RTC unconfirmed” mean the system time has changed. The RTC
may also have accepted the new time even if verification failed or timed out.
Tap **Done** and check the time after the next restart.

### Navigation

- **Clock.** The [built-in watchface](../../system/clock.json) shows the date
  above the time. The bar at the right edge marks where the launcher slides in.
  Swipe left anywhere to open Apps. Reverse quickly to the
  right before lifting your finger to cancel.
- **Watch faces.** Hold the clock for 0.6 seconds. On an interactive Lua
  face, hold the right edge. For quick settings, swipe down from the top
  edge without pausing. Once the chooser opens, lift your finger.
  Swipe left or right, or tap the arrows to browse. **Current** marks
  the saved face. Tap **Preview** to see it full screen, then tap once
  to return. Tap **Apply** to save, or use
  the top-left arrow to leave without making changes. **Default** jumps to
  the built-in face. Confirm with **Apply** to switch back. Core falls back to
  the built-in clock if the selected package is removed or fails validation
  at startup.
- **Home.** Swipe up from the bottom edge of an app to return to the selected
  watchface. Start higher to scroll a list. This gesture cannot dismiss
  system confirmation prompts.
- **Apps.** Tap a row to launch an app. Swipe up or down to scroll.
  With more than four rows, an indicator appears on the right. You can start
  scrolling on it. A short tap on the indicator never opens an app.
  Touch a moving list to stop it. Swipe right to return to the watchface.
  A swipe up from the bottom edge also works. When you return from an app
  or swipe left again from the watchface, the same rows appear. Button
  navigation resumes on the selected row. Restarting Core or changing the
  app catalog returns the list to the top. Open Watch faces to browse
  installed faces. A package containing both a face and an app keeps an
  independent row for its app.
- **Settings.** Tap Language to switch between English and Russian.
  If saving fails, the previous language stays active. Dismiss the error and tap Language to retry.
  Seconds enables a seconds display on the built-in clock. Bluetooth
  can be toggled when available. In Date & time, the − and + buttons adjust the UTC offset
  in 15-minute steps from −12:00 to +14:00. Each button becomes inactive at
  its limit. Lifting your finger over the other button cancels the change.
- **Screen timeout.** In Display, tap this row to choose how long the screen
  can stay on without input. Each tap cycles through 5, 10, 15, 30 and 60 seconds,
  then back to 5. The default is 15 seconds. Settings saves the change immediately.
  If saving fails, the previous interval stays in effect. The OS controls display
  shutdown.
- **Animations off.** The clock stays still until you release your finger,
  then Apps opens immediately. Lists scroll without inertia or overscroll.
  The power-on screen shows the complete mark from the start.
- **[Events](SYSTEM-CALENDAR.md).** Swipe left or right across the grid to
  change months. Tap a date for the day’s events. Back returns from the day
  to the month and from the month to Apps.
- **Services.** Tap a row to open [service controls](BACKGROUND-SERVICES.md).
  Back returns to the list, then to Apps.
- **System messages.** The action button sits at the bottom. You can cancel
  reception or verification of a package. The button becomes inactive during
  saving and removal. Compare the pairing code with Flare and confirm in
  Flare. You can reject the request on the watch.

### Quick settings from the watchface

Swipe down from the top edge of the watchface and lift your finger. Swipe up
on the panel or tap the chevron at the top left to return to the clock.

![Quick settings with sound enabled](../../.github/assets/quick-en.png)

- The top line shows the active profile. Tap **Use Economy** from Balanced,
  Performance or Night. **Turn economy off** always selects **Balanced** and
  preserves your personal settings. If saving fails, the panel shows an error
  alongside the active profile.
- In **Watch only**, tap **Exit** for Balanced or **Economy** to switch directly
  to Economy. Both actions close the panel. The Settings gear is disabled here.
- The percentage beside the sun shows the acknowledged brightness. A profile
  cap appears beside it when applicable. A dash means the level is unknown.
  Tap the track or drag the slider to preview a percentage. Release on the
  track to save manual mode and a brightness level from 5 to 100% together.
  The backlight may take up to a second to change. Move off the track before
  lifting your finger to cancel.
- Auto appears when an ambient light sensor is available. Tap again to
  restore your saved manual brightness.
- Tap the bell to switch sound modes. In Night, **Alerts on** refers to the
  built-in alarms and timer. If the bell shows Error, tap again to retry the saved mode.
- The gear opens the built-in Settings app. Gray controls are unavailable.
  For example, a build without Lua supports the panel but disables the
  built-in Settings app. A pairing request takes priority and closes the panel.

The profile action occupies 256×44 pixels. In Watch only, two 124×44 targets
with an 8-pixel gap share this row. The brightness and Auto targets are 60
pixels tall. Sound and Settings each occupy 124×54 pixels.

The [Economy capture](../../.github/assets/quick-economy-en.png) shows the active profile and brightness cap.
These Core captures show [Auto with a simulated light sensor](../../.github/assets/quick-automatic.png)
and [the panel without Lua or a light sensor](../../.github/assets/quick-no-lua.png).

#### Second quick settings page

Swipe left across the panel, for example over Sound and Settings. Swipe right
to return. The longer mark at the bottom indicates the current page. Start
outside the brightness slider. A gesture starting on the slider controls only
brightness. Leaving the slider cancels the change and keeps the panel open.

![Tools](../../.github/assets/quick-tools-en.png)
![Flashlight brightness](../../.github/assets/quick-flash-en.png)
![Touch guard](../../.github/assets/quick-lock-en.png)

- **Bluetooth** shows the latest state reported by the watch. **Starting** and
  **Stopping** mark transitions. **Advertising** means the watch is broadcasting
  its presence. **Connected** means there is a Bluetooth LE link. The peer could
  be any client. This label confirms neither pairing nor a Flare session.
  **Off**, **Unavailable** and **Error** mean the radio is off, the state is
  unavailable or the adapter reported a failure, respectively.
  If Bluetooth is enabled but the startup check fails and the radio stays off,
  the panel shows **Error**. Retry enabling Bluetooth after the problem clears.
  A rejected settings change leaves **Connected** or **Advertising** visible.
  Without a link snapshot, **On** and **Off** show the local setting.
  **Unavailable** then indicates missing policy support and **Error** a failed policy check.
- **Flashlight** fills the screen with white. Drag up anywhere to brighten
  it or down to dim it. The range runs from 5% to the profile maximum.
  Lift your finger to hide the scale and keep that level until you leave.
  A cancelled drag restores the previous level. Tap to return to Tools.
  Saved brightness, automatic mode and the screen timeout stay unchanged.
  Without brightness control, the screen still lights up white and accepts a tap.
- **Lock touch input** prevents accidental taps until you unlock or restart.
  Hold Unlock for two seconds and lift your finger when Release appears.
  Moving more than eight pixels across both axes combined, leaving the target
  or losing contact cancels the hold. System alerts take over the display.
  This feature provides no data protection.

Each tile measures 124×160 pixels with an 8-pixel gap. The unlock button
measures 232×68 pixels. Both pages and tools work without Lua.

The vertical drag starts beyond 8 pixels when vertical travel is at least
1.5 times horizontal travel. A 152-pixel drag covers the full range.
Moving more than 8 pixels in total across both axes cancels the tap,
even when the finger returns. **Target** marks a pending percentage.
After a successful `Platform::brightness_apply` the label shows the profile
limit. A failed write shows **Brightness error** and retries after one second.
An idle flashlight adds no timer.

PWR closes the flashlight and returns `false` so the OS can handle the button.
After a successful `displayOff()`, including a timeout, call
`Core::notifyDisplayOff()` on the owner thread. Skip this call if shutdown
failed. It cancels only the flashlight or its pending gesture. It leaves
touch guard and app focus intact. Pairing, alarms and foreground changes also
end the flashlight. On exit Core immediately restores the current policy
with the latest profile ceiling, automatic reading or manual setting.

After confirmed shutdown Core releases only the system ambient-light demand.
On leaving off, call `Core::notifyDisplayWake()` once on the owner thread before
checking brightness restoration. This includes button, gesture and alert wakes.
Core resumes automatic brightness and holds the last confirmed policy level,
subject to the current profile cap, for up to one second. If no fresh sample
arrives, it moves toward the configured fallback by at most five percentage
points per second. Other sensor consumers and timers continue during sleep.

Check `Core::brightnessRestorePending()` after `scene()` and before revealing
the screen. While it returns `true`, withhold ordinary frames. Core also
skips synchronous `Platform::present` during recovery. After acknowledgement,
draw a full frame before revealing it. Service `tick()` at `nextWake(display)`.
The first retry is due after one second. If it fails, an active display
keeps a one-second retry deadline. An off display waits for an independent
wake. Use `DisplayState::active` when waiting to show a requested frame,
even if the backlight is still hidden.

**OS adapter.** Rebuild C++ consumers with the updated `Platform` and factory
`system.status` v10. The optional `Platform::ble_link_state` callback returns a
cached `flint::BleLinkState` GAP snapshot without I/O or side effects. While the
tools page is visible, Core reads it on the next existing tick. A change updates
the label without interrupting a touch or scheduling periodic wakeups.

Before handling a short PWR click, call
`Core::consumePowerButton(display)` on the Core owner thread with the display
state before the click. If it returns `true`, suppress the press, hold and
release, run `tick()` and leave the screen on. This closes app details or
releases the guard and shows the second page. After panel shutdown,
pass `DisplayState::off`. The call returns `false` so the OS can wake the screen
with the guard intact. Deliver `focus_lost` on focus loss to cancel a hold.
If Companion replaces the clock, the previous guard stops consuming PWR
immediately, even before the next tick.

### When an alert interrupts a gesture

An [alarm](ALARMS.md) or [countdown alert](SYSTEM-TIMER.md) closes the [face chooser](WATCHFACES.md) and quick
settings. Lifting your finger after the interruption cannot change a setting
or dismiss the alert. During pairing and package operations the system prompt
keeps control. When it closes, the alert returns if its 30 seconds have not
elapsed. A hold only opens the chooser on the watch face. Tap a preview to
return to the menu.

### Host checks

Run these commands from the repository root for a built SDK with Lua.
Replace `build/docs-sdk` with your build directory. For a Lua-free build,
use `-R "^(spark_interaction|quick_settings|clock_chooser|watchfaces)$"` and skip the combined
overview.

```sh
ctest --test-dir build/docs-sdk -C Debug -R "^(spark_interaction|quick_settings|clock_chooser|touch_navigation|system_ui|services_ui|alarms|system_calendar|system_timer|calendar|calculator|timer|stopwatch|watchfaces|calendar_timer_budget)$" --output-on-failure
python3 tests/spark_gallery.py build/docs-sdk
```

| Check | Scenarios | PPM directory in the build |
| --- | --- | --- |
| `spark_interaction` | Dusk, gestures, pairing, alarms and return to the clock | `spark-previews/` |
| `quick_settings`, `clock_chooser` | Brightness, sound, unavailable controls, selection, preview and Back | `quick-previews/`, `chooser-previews/` |
| `touch_navigation` | Power-on, swipe, reversal, re-grab, scrolling and reduced motion | `touch-previews/` |
| `system_ui` | RU/EN, long names, empty list, UTC limits, package operations and pairing | `system-ui-previews/` |
| `services_ui` | Service controls, cancelled touch, instance replacement and keyboard selection | `services-previews/` |
| `alarms` | Unset time, three entries, repeats, ringing and snooze | `alarm-previews/` |
| `system_calendar` | Local dates, month navigation, keyboard, storage and recovery | `system-calendar-previews/` |
| `system_timer` | Background countdown, repeat, alert priority and return to the app | `system-timer-previews/` |
| `calendar`, `calculator`, `timer`, `stopwatch` | Month boundaries, extreme values, errors, presses and cancellation | `calendar-previews/`, `calculator-previews/`, `timer-previews/`, `stopwatch-previews/` |
| `watchfaces` | Ten styles with Lua, eight without, unavailable RTC, leap day and midnight | `watchface-previews/` |

The [corner check](../../tests/spark_screen.h) compares painted pixels with
the scene’s solid background, including vertical scroll frames. Content
temporarily crosses the edges during horizontal screen transitions, so check
both endpoints. Artwork extending into the curve needs a separate background
reference.

The script assembles `spark-ui.png`, `controls-ru.png`, `controls-en.png`,
`icons-ru.png` and `icons-en.png` in the build directory from rectangular PPMs
produced by the SDK renderer. The `system_ui` test checks every 48×48 launcher
icon against the package artwork pixel by pixel. The Services scenarios use Runtime with
a test catalog. The other captures use Core. Host checks need no battery.
Never substitute a fictitious percentage when data is unavailable.
`calendar_timer_budget` also checks startup with 31 KiB for Lua. Verify LCD
readability and touch response on the device.

## Text placement

Application authors own layout: reserve screen margins, translations, long values and
non-overlapping regions. Rendering does not automatically repair layout, shrink fonts or scroll text.
Ordinary `kind: "text"` retains free positioning: `y` is a baseline; `center` aligns around `x`.

An optional bounded block explicitly supplies `overflow`, `w` and `h`:

```json
{"kind":"text","x":12,"y":128,"w":256,"h":84,
 "text":"Status: ${app.status}","overflow":"wrap"}
```

Place this fragment in `components[].ui`, after the required 280×240 background rectangle.
The [UI + service example](../../examples/thermometer-service/project.json) uses it.
Keep the next field below `y + h` and the right edge within the screen.

For a bounded block, `x,y` mean the **top-left corner**; `w,h` are integer pixels in 1..640.
`center: true` centers each line inside the box. The selected font is never changed.

| `overflow` | Behavior |
| --- | --- |
| `clip` | Single line, clipped to the box. |
| `ellipsis` | Single line; replace trailing complete UTF-8 codepoints with `…` when necessary. |
| `wrap` | Break at spaces/explicit `\n`; split long words between codepoints. Lines do not overlap. Add `…` on the last visible line when text remains. |

Font metrics determine line height. A box too short for one complete line displays no text;
neither the font nor box is automatically adjusted. Test the actual font and translations.
Canvas clipping protects screen boundaries but does not make a layout correct.

Boxes add no scene operations, dynamic buffers or periodic wakeups. Existing text/scene
limits remain. Authors should provide a separate details view, explicit expansion or scrolling
when users need the full content; truncated text does not become readable automatically.

ContractRevision `0x20261115` extends text operation flags without changing operation size
or nominal package/API/Companion versions. Rebuild packages, factory and both consumers;
old incompatible packages/peers are rejected. Do not erase private storage or grants.
Check: `ctest --test-dir build/docs-sdk -C Debug -R text_layout --output-on-failure`.

The complete [text-layout example](../../examples/text-layout/project.json) demonstrates
wrapping, ellipsis, long words and ordinary baseline text. Its margins were checked on
the current rounded Spark LCD; validate the geometry again for other panels.
