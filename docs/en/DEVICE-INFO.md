# Device Info

[Index](INDEX.md) · [Русский](../ru/DEVICE-INFO.md) · [Ignite project](../../examples/device-info/project.json)

[Install](APP-QUICKSTART.md) `flint.device-info` and select **Device Info** in the launcher. Tap the top-left arrow to return to the same position in the list.

![Spark profile in the Ignite simulator](device-info.png)

- **Model and screen.** The `flint_spark` profile shows FlinT Spark and the app canvas dimensions in pixels. The Simulator heading identifies the stock Ignite simulator.
- **Build.** The ID distinguishes builds that share a version number. Long IDs fit the available width by showing a prefix followed by an ellipsis. The screenshot shows the simulator build ID.
- **Power mode.** Changes made from a computer appear within two seconds. Entering Watch only closes the app. You can reopen it after leaving that mode.

Missing values appear as Unavailable. An unfamiliar nonempty device profile appears under its own ID, shortened to fit if needed.

The app reads `profile` and `build_id` through `system.info` at launch. While active and focused, it checks only `power_profile` through `system.settings.read`. It refreshes immediately when focus returns. The app leaves settings unchanged.
