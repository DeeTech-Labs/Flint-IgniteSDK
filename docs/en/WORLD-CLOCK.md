# World Clock

[Index](INDEX.md) · [Русский](../ru/WORLD-CLOCK.md) · [Ignite project](../../examples/world-clock/project.json)

[Install](APP-QUICKSTART.md) `flint.world-clock` and open **World Clock**. The top row shows local watch time. Choose 12-hour or 24-hour time in Settings.

![Local time and three UTC offsets on Spark](world-clock.png)

1. Tap **+ Add**. New rows start at UTC+00:00.
2. Use **−1 h**, **+1 h**, **−1 m** and **+1 m** to set an offset from UTC−12:00 through UTC+14:00. Hold a button to repeat.
3. Tap **Save**. Tap a saved row to edit or remove it. The back arrow discards edits. If **Save failed** appears, wait a second and try again. The previous value stays saved.

The number beside an offset counts calendar days relative to the local watch date. For example, **+2** means the day after tomorrow and **−1** means yesterday. Matching dates have no marker. Offsets are fixed. Adjust them manually for seasonal changes.

Dashes indicate missing time. **Check time** indicates approximate time restored from a checkpoint. Sync the watch in Flare. The package stores the list privately and uninstalling the package removes it.

A **Read failed** row is locked. Close and reopen World Clock to read saved offsets again. The list refreshes when the computer changes the time or display format. An open editor keeps its draft.
