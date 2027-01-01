# Text and layout

[Index](INDEX.md) · [Canonical Russian](../ru/UI-LAYOUT.md)

## FlinT Spark system screens

The **280×240** canvas covers a 32.63×27.97 mm active display area. Each
visible corner has a radius of 5 mm, about **43 pixels**. Leave clearance
around the curve. Check the painted pixels of text, icons and button
backgrounds, including their pressed states.

[Apps](../../system/launcher.json), [Settings](../../system/settings.json),
[Services](../../system/services.json) and [Countdown](SYSTEM-TIMER.md) use a 56 px header. The circular
Back button on the left is 38 px across with a 58×56 px touch target.
Cards start 12 px from the edge. The palette uses `theme.surface` for cards,
`theme.pressed` for press feedback, `theme.accent` for active controls and
`theme.muted` for unavailable controls.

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
- **Apps.** The built-in clock is already on the home screen. One or two apps
  each get a full-width tile. Three or more use two columns with a lone final
  tile spanning both. Scroll up to see the fifth and subsequent apps.
- **Settings.** Tap the globe and language code to switch between English and
  Russian. Seconds enables a seconds display on the built-in clock. Bluetooth
  can be toggled when available. The − and + buttons adjust the UTC offset
  in 15-minute steps from −12:00 to +14:00. Each button becomes inactive at
  its limit. Lifting your finger over the other button cancels the change.
- **Screen timeout.** In Settings, tap this row to choose how long the screen
  can stay on without input. Each tap cycles through 5, 10, 15, 30 and 60 seconds,
  then back to 5. The default is 15 seconds. Settings saves the change immediately.
  If saving fails, the previous interval stays in effect. The OS controls display
  shutdown.
- **Reduce motion.** The clock stays still until you release your finger,
  then Apps opens immediately. Lists scroll without inertia or overscroll.
  The power-on screen shows the complete mark from the start.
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

- Tap the track or drag the slider to preview a percentage. Release on the
  track to save manual mode and a brightness level from 5 to 100% together.
  The backlight may take up to a second to change. Move off the track before
  lifting your finger to cancel.
- Auto appears when an ambient light sensor is available. Tap again to
  restore your saved manual brightness.
- The bell shows the current sound mode. Tap to switch modes. If it shows
  Error, tap again to retry applying the saved mode.
- The gear opens the built-in Settings app. Gray controls are unavailable.
  For example, a build without Lua supports the panel but disables the
  built-in Settings app. A pairing request takes priority and closes the panel.

These Core captures show [Auto with a simulated light sensor](../../.github/assets/quick-automatic.png)
and [the panel without Lua or a light sensor](../../.github/assets/quick-no-lua.png).

### When an alert interrupts a gesture

An [alarm](ALARMS.md) or [countdown alert](SYSTEM-TIMER.md) closes the [face chooser](WATCHFACES.md) and quick
settings. Lifting your finger after the interruption cannot change a setting
or dismiss the alert. During pairing and package operations the system prompt
keeps control. When it closes, the alert returns if its 30 seconds have not
elapsed. A hold only opens the chooser on the watch face. Tap a preview to
return to the menu.

### Host checks

For an SDK build with Lua, run these checks from the repository root.
Replace `build/docs-sdk` with your build directory. Without Lua, use
`-R "^(spark_interaction|clock_chooser|quick_settings)$"`.

```sh
ctest --test-dir build/docs-sdk -C Debug -R "^(spark_interaction|clock_chooser|alarms|system_timer|quick_settings|touch_navigation|system_ui|services_ui)$" --output-on-failure
```

| Check | Scenarios | PPM directory in the build |
| --- | --- | --- |
| `spark_interaction` | Dusk, gestures, pairing, alarms and return to the clock | `spark-previews/` |
| `clock_chooser` | Hold, preview, selection and recovery | `chooser-previews/` |
| `system_timer` | Background countdown, repeat, alert priority and return to the app | `system-timer-previews/` |
| `alarms` | Scheduling, snooze and the Lua editor | `alarm-previews/` |
| `quick_settings` | Brightness, sound, cancellation, errors and pairing with and without Lua | `quick-previews/` |
| `touch_navigation` | Power-on, swipe, reversal, re-grab, scrolling, settings and reduced motion | `touch-previews/` |
| `system_ui` | English and Russian screens, long names, empty grid, package operations, errors and pairing | `system-ui-previews/` |
| `services_ui` | Service list and controls, cancelled touch, instance replacement and keyboard selection | `services-previews/` |

The SDK rasterizer produces the previews. The `system_ui` and `services_ui`
tests check painted frames against the [Spark corner mask](../../tests/spark_screen.h).
Verify physical readability and touch response on the device.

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
