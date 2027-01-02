# Hello World

[Index](INDEX.md) · [Русский](../ru/HELLO-WORLD.md) · [Source](../../examples/hello-world/project.json)

After building the SDK, find the package at `<build>/generated/examples/hello-world/sample.ignit`. Installation copies it to `<prefix>/share/FlintIgniteSDK/examples/hello-world/sample.ignit`.

Create a new folder that you can write to, such as `hello-world` in Documents. Copy `<prefix>/share/FlintIgniteSDK/examples/hello-world/project.json` into it. Open a terminal in **your copy** and run the commands below. On Linux and macOS, add `<prefix>/bin` to PATH. In PowerShell, replace `ignite` with `python "C:\path to SDK\bin\ignite"` using your installation path.

```sh
mkdir build
ignite build project.json build/hello.ignit
ignite run build/hello.ignit --image build/hello.ppm
```

![Hello World on the 280×240 Spark canvas](hello-world.png)

The single component draws a background and centers the greeting at x = 140 with a baseline at y = 130. It needs only `ui.render` and runs without Lua.

Edit `text` in your local `project.json`, save the file and repeat the two `ignite` commands. Open `build/hello.ppm` to see your new greeting. The installed SDK stays unchanged.
