# Hello World

[Index](INDEX.md) · [Русский](../ru/HELLO-WORLD.md) · [Source](../../examples/hello-world/project.json)

After building the SDK, find the package at `<build>/generated/examples/hello-world/sample.ignit`. Installation copies it to `<prefix>/share/FlintIgniteSDK/examples/hello-world/sample.ignit`.

From the SDK data directory, build the app and render its first frame with the installed CLI.

```sh
ignite build examples/hello-world/project.json hello.ignit
ignite run hello.ignit --image hello.ppm
```

![Hello World on the 280×240 Spark canvas](hello-world.png)

The single component draws a background and centers the greeting at x = 140 with a baseline at y = 130. It needs only `ui.render` and runs without Lua. Change the `text` value and repeat both commands to see your greeting.
