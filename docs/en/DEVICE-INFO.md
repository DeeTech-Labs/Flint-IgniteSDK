# Device Info

[Index](INDEX.md) · [Русский](../ru/DEVICE-INFO.md) · [Ignite project](../../examples/device-info/project.json)

[Install](APP-QUICKSTART.md) `flint.device-info` and select **Device Info** in the launcher. Tap the top-left arrow to return to the same position in the list.

![Spark profile in the Ignite simulator](device-info.png)

- **Model and screen.** The `flint_spark` profile shows FlinT Spark and the app canvas dimensions in pixels. The Simulator heading identifies the Ignite simulator or Flare preview.
- **Build.** The ID distinguishes builds that share a version number. Long IDs fit the available width by showing a prefix followed by an ellipsis. The screenshot shows the simulator build ID.
- **Power mode.** Core signals a profile change when you select another mode on the computer. Entering Watch only closes the app. You can reopen it after leaving that mode.

Missing values appear as Unavailable. An unfamiliar nonempty device profile appears under its own ID, shortened to fit if needed.

The app reads `profile` and `build_id` through `system.info` at launch. It reads the language and power mode on `preferences_changed`, resume and focus return. It schedules no periodic wake-ups. Live language and power changes require Core support for `preferences_changed`. The app declares both `CapPreferenceEvents` and `CapTouchBounds`. If either is missing, update the firmware before installation. The app leaves settings unchanged.
