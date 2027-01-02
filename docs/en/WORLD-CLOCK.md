# World Clock

[Index](INDEX.md) · [Русский](../ru/WORLD-CLOCK.md) · [Ignite project](../../examples/world-clock/project.json)

[Install](APP-QUICKSTART.md) `flint.world-clock` and open **World Clock**. The top row shows local watch time. Choose 12-hour or 24-hour time in Settings.

![Local time and three UTC offsets on Spark](world-clock.png)

1. Tap **+ Add**. New rows start at UTC+00:00.
2. Use **−1 h**, **+1 h**, **−1 m** and **+1 m** to set an offset from UTC−12:00 through UTC+14:00. Hold a button to repeat.
3. Tap **Save**. Tap a saved row to edit or remove it. The back arrow discards edits. If **Save failed** appears, wait a second and try again. The previous value stays saved.

Slide off the button to cancel removal. The offset stays saved even if you move back and release over the button. Package version 3 requires the matching firmware with [touch bounds](LUA-API.md). If the device lacks `CapTouchBounds` (65536), installation returns `not_supported`. Update the watch firmware before retrying.

If you installed an earlier v2 preview, install v3 over it to keep your saved offsets. Uninstalling the app deletes its private data.

The number beside an offset counts calendar days relative to the local watch date. For example, **+2** means the day after tomorrow and **−1** means yesterday. Matching dates have no marker. Offsets are fixed. Adjust them manually for seasonal changes.

Dashes indicate missing time. **Check time** appears if Core restored a checkpoint or the app could not determine the source of the time. Sync the watch in Flare. Detecting the source and refreshing the list immediately after synchronization require a Core with [`time_source` and `time_changed`](LUA-API.md). Install the app and firmware from the same version set.

The app stores the list of offsets privately. Uninstalling the app removes the list.

A **Read failed** row is locked. Close and reopen World Clock to read saved offsets again. The list refreshes when the computer changes the time or display format. An open editor keeps its draft.
