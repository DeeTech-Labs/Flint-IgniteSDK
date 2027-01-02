# Ignite Steps · list and detail screens

[Index](INDEX.md) · [Русский](../ru/MULTI-SCREEN.md) · [Project](../../examples/multi-screen/project.json) · [Lua](../../examples/multi-screen/main.lua) · [Scenario](../../examples/multi-screen/scenario.json)

Open **Ignite Steps** (`example.multi-screen`) and tap **Build a package**. The detail screen explains the inputs to `ignite build`. Tap the upper-left arrow to return. The second card stays highlighted. From the list, the same arrow opens the launcher. A fresh launch starts on the first card.

![Step two selected after returning to the list](multi-screen.png)
![Details of the build step](multi-screen-detail.png)

## Run the example

With the [Lua-enabled SDK](SDK.md) installed and `ignite` on PATH, run these commands from the SDK source root. For an installed copy, start in the directory containing `examples/` under `share/FlintIgniteSDK` or copy the example into a writable workspace with the same layout.

```sh
mkdir -p build
ignite build examples/multi-screen/project.json build/steps.ignit
ignite run build/steps.ignit --locale en --scenario examples/multi-screen/scenario.json --image build/steps.ppm
```

The installed SDK also includes `examples/multi-screen/sample.ignit`. CMake generates it under `generated/examples/multi-screen/` in the build directory. Use `--locale ru` for Russian. The scenario uses `rotate` to move one row and `press` to open or return. It visits all three cards, resumes in the detail view, then restarts the app. The image shows the final list.

## How navigation works

- `selected` keeps the row number in RAM. `details` chooses the active view. Both views share the header in one foreground component. In `show()`, the groups starting at `ui.first` and `ui.panel` alternate visibility. Keep each group contiguous when editing the scene.
- `hit()` accepts only visible targets. A tap completes on release of the original pointer. Leaving the target or moving more than eight pixels in Manhattan distance cancels it. Rectangular and diagonal bounds catch a move out and back between ticks.
- `ignite.schedule(0)` disables periodic updates. A language change redraws the current view and cancels a pending tap. The example requires `CapTouchBounds` and `CapPreferenceEvents`. Its internal budget is 48 KiB with a 4096-instruction limit per handler.
- The `multi_screen` CTest runs real touch events through Core, checks rounded-corner clearance and compares both documented views with the rendered frames.
