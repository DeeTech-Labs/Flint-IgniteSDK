# Three Spark examples

[Index](INDEX.md) · [Русский](../ru/VISUAL-EXAMPLES.md) · [SDK](SDK.md)

Copy the [counter](../../examples/counter/project.json), [icons](../../examples/icons/project.json) and [text-layout](../../examples/text-layout/project.json) directories from `<prefix>/share/FlintIgniteSDK/examples/` into one writable folder. Keep the PNG assets and scenarios with their projects. Open a terminal in that folder. Add `<prefix>/bin` to PATH or replace `ignite` with `python "C:\SDK\bin\ignite"` in PowerShell, using your installation path.

## Icons

This example runs without Lua. From left to right, the screen shows an indexed image (INDEX8), an A4 mask tinted with the theme accent and an RGB565+A8 image. Match resource IDs 100, 101 and 103 in the [project](../../examples/icons/project.json) to the three image nodes.

```sh
ignite build icons/project.json icons.ignit
ignite run icons.ignit --image icons.ppm
```

![Three FLIM images on one screen](icons-example.png)

## Counter

Use a Lua-enabled build. The [scenario](../../examples/counter/scenario.json) presses the button twice, waits for the save retry and reboots the simulator. The final frame shows `Count: 2` and `Restored`. Compare the `press` and `timer` handlers in [main.lua](../../examples/counter/main.lua).

```sh
ignite build counter/project.json counter.ignit
ignite run counter.ignit --scenario counter/scenario.json --image counter.ppm
```

![Counter after reboot](counter.png)

## Text Layout

Use a Lua-enabled build. Two presses in the [scenario](../../examples/text-layout/scenario.json) switch to a short message and back. The top box wraps words, the middle line ends in an ellipsis and the bottom box wraps a string without spaces across three lines and ends it with an ellipsis. Compare the `overflow` settings in the [project](../../examples/text-layout/project.json).

```sh
ignite build text-layout/project.json text-layout.ignit
ignite run text-layout.ignit --scenario text-layout/scenario.json --image text-layout.ppm
```

![Wrapping and ellipsis](text-layout.png)

Open the PPM files in an image viewer. Each scenario run uses fresh temporary storage.
