# Your first Ignite application

[Index](INDEX.md) · [Russian](../ru/APP-QUICKSTART.md) · [Lua reference](LUA-API.md)

## 1. Tools

Install Git, CMake 3.21+, a C/C++20 compiler and Python 3.11+/Pillow. Lua 5.4.9 is
bundled. On Windows use a Visual Studio developer shell or one consistent MinGW kit.
Run these PowerShell commands from the **IgniteSDK** root:

```powershell
python -m venv build/docs-venv
build/docs-venv/Scripts/python -m pip install Pillow
cmake -S . -B build/docs-sdk -DPython3_EXECUTABLE="$PWD/build/docs-venv/Scripts/python.exe"
cmake --build build/docs-sdk --config Debug --parallel 2
ctest --test-dir build/docs-sdk -C Debug --output-on-failure
```

Expect `100% tests passed`. Linux/macOS: use `python3`, the interpreter at
`build/docs-venv/bin/python`, add `-DCMAKE_BUILD_TYPE=Debug`, and use executables in
`build/docs-sdk/` instead of `Debug/`. These adaptations are instructions, not a claim
of execution on every OS. Pillow is needed at configure time for factory assets too.

On Windows Ninja/MinGW replace `build/docs-sdk/Debug/ignite-check.exe` and `ignite-run.exe` with `build/docs-sdk/ignite-check.exe` and `build/docs-sdk/ignite-run.exe`; the Debug directory is Visual Studio-specific.

Create temp/ for CLI scratch; PowerShell: `$env:TEMP="$PWD/temp"; $env:TMP=$env:TEMP`; Linux/macOS: `mkdir -p temp; export TMPDIR="$PWD/temp"`.

## 2. Build and validate

`init` creates a declarative watchface without Lua and refuses an existing destination.
Use the maintained counter example for Lua/input:

```powershell
build/docs-venv/Scripts/python tools/ignite.py init build/my-clock --id demo.clock --publisher demo
build/docs-venv/Scripts/python tools/ignite.py build build/my-clock/project.json build/my-clock.ignit --validator build/docs-sdk/Debug/ignite-check.exe
build/docs-venv/Scripts/python tools/ignite.py check build/my-clock.ignit --validator build/docs-sdk/Debug/ignite-check.exe
build/docs-venv/Scripts/python tools/ignite.py run build/my-clock.ignit --time 12:34 --locale en --image build/my-clock.ppm --runner build/docs-sdk/Debug/ignite-run.exe
build/docs-venv/Scripts/python tools/ignite.py build examples/counter/project.json build/counter.ignit --validator build/docs-sdk/Debug/ignite-check.exe
build/docs-venv/Scripts/python tools/ignite.py run build/counter.ignit --scenario examples/counter/scenario.json --runner build/docs-sdk/Debug/ignite-run.exe --image build/counter.ppm
```

Check for `runtime_compatible:true` in the validation report and open `build/my-clock.ppm`.
The 280×240 image should show “Clock”, 12:34 and 01.01.2025.
Repeating the command gives the same `pixel_hash`. The separate counter scenario tests input.
See [preview options](SDK.md) for details. For interactive Preview, build Flare,
start Simulator and open Ignite Studio. Host tests do not verify board capacity,
physical USB/BLE or publisher signatures.

### FlinT Ignite Tools for VS Code

After building in section 1, run these commands from the SDK root. On Linux and
macOS use `python3` for `python`. Packaging uses the Python standard library and
includes the schema from this SDK revision. These commands use a separate profile
and extension directory. Repeat the last command to reopen this environment.

```powershell
cmake --install build/docs-sdk --config Debug --prefix build/sdk
python editors/vscode/package.py
code --user-data-dir temp/vscode-profile --extensions-dir temp/vscode-extensions --install-extension build/vscode/flint-ignite.vsix --force
code --user-data-dir temp/vscode-profile --extensions-dir temp/vscode-extensions examples/counter
```

To test the VSIX after packaging, use Node.js 22 and run `python editors/vscode/verify.py`
from the SDK root with the Python interpreter that has Pillow. Add `--host` to launch
VS Code with a temporary profile and an example copy under `build/`. This requires a
graphical session and the `code` command on PATH.

In VS Code User Settings, set `flintIgnite.cliPath` to the absolute path of
`build/sdk/bin/ignite` (extensionless on Windows too) and `flintIgnite.pythonPath`
to the absolute path of the interpreter with Pillow from section 1.
The default interpreter is `python3` or `python.exe` on Windows. Keep the installed
validator, simulator and `ignite-preview` directory beside the script. Set executable
paths at user level. Restricted Mode supports Lua assistance.
Enabling the schema and running the CLI require workspace trust.

Open an Ignite `project.json` and run **Ignite: Enable Schema for Current Project**.
The command adds an exact path mapping to `json.schemas` in folder settings.
It points to the local schema bundled with the extension. Remove the entry to
disable validation. Project discovery looks for string `id` and `publisher` fields
and a `components` array. Manifests declaring `$schema` are skipped.

Type
`ignite.` or `ignite.sensors.` in a Lua file for completions with signatures.
Highlighting and suggestions cover the [SDK API](LUA-API.md). Availability
depends on component type, enabled APIs and permissions.

In a trusted local workspace, save your files and open the Command Palette.

- **Ignite: Diagnose SDK** runs `ignite doctor` and shows the results in the Ignite output channel.
- **Ignite: Initialize Project** creates a declarative watchface. Enter a new directory name, project ID and publisher ID.
- **Ignite: Build Project** finds the nearest Ignite manifest above the active file within the workspace and builds the project into `build/ignite.ignit` relative to `project.json`. Replacement requires a regular file with one link and a matching project ID and publisher confirmed by `ignite check`. Move conflicting files to another location first.
- **Ignite: Check Package** validates that package on disk and reports to the Ignite output channel. Build first after source edits.
- **Ignite: Preview Project** rebuilds and displays the first frame of `ignite run` with no simulated presses. This includes the watchface created by `init`.
- **Ignite: Preview Scenario** rebuilds the project, replays the open JSON scenario through `ignite run --scenario` and displays the final frame. From `project.json` or Lua it uses `scenario.json` next to the project file or prompts for a file. Try `examples/counter/scenario.json`. Use Problems to jump to a failed step.

Both preview commands compile into a unique temporary directory under `build/` and remove it after the run. Only **Build Project** updates the saved package.

For multiple `app` or `watchface` components, select the screen from the list.
Both modes use `flintIgnite.previewTime` (e.g. `12:34`) and `flintIgnite.previewLocale`
(`ru` or `en`). Leave these empty for CLI defaults. Each replay uses fresh temporary
storage. The Ignite output channel shows the simulator report with `pixel_hash`.

Problems entries link to JSON locations or the start of the file when the CLI
provides no position. Skip the manual schema mapping below when using the extension.

## 3. Project layout

For completion and field validation in VS Code, add this mapping to your workspace
settings. This example assumes the SDK is the workspace root. For a standalone
project, use the absolute file URI of the [schema](../../spec/project.schema.json).

```json
{
    "json.schemas": [
        { "fileMatch": ["${workspaceFolder}/examples/counter/project.json"], "url": "./spec/project.schema.json" }
    ]
}
```

The compiler rejects a `$schema` field in `project.json`. Run `ignite build` and
`ignite check` to verify references, unique identifiers, capability bits and byte
limits. To test the schema, use Python `jsonschema` 4 with Draft 2020-12 support
and run `python3 tests/test_project_schema.py` from the SDK root.

[counter/project.json](../../examples/counter/project.json) is the complete buildable
example. Root fields are `id/name/publisher/version/components`, resources and icons.
Each component owns `type/budget/capabilities/permissions/logic` and UI if applicable.
`app_api/sensor_api/ipc_api` belong inside a component; old root fields are rejected.
Compiler reads `logic.path` and up to eight `logic.includes` within the project root,
combining at most 16 KiB of Lua. Runtime has no `require`.

Declarations request access; a trusted user action creates a Core grant. Publisher
metadata is not proof of authenticity. The 48..144 KiB Lua budget includes native
and loader allowances, not just Lua heap. Do not silently raise quotas after OOM.

## 4. Sensors and a service

Build/check [sensors](../../examples/sensors/project.json) first. Temperature needs
`sensor_api:1`, `app_api:1`, Lua capability 64 and the component declaration
`sensors.temperature`, then an explicit persistent grant in Ignite Hub. Source 0
selects a deterministic source for the requested channels. Calls read a cache or
queue work; Lua never waits for I2C/conversion. Absence/errors are not zero readings.
See [units, callbacks and freshness](SENSORS.md).

[thermometer-service](../../examples/thermometer-service/project.json) contains UI
`main` and service `worker` in separate VMs, with statically included `shared.lua`:

```powershell
build/docs-venv/Scripts/python tools/ignite.py build examples/thermometer-service/project.json build/thermometer.ignit --validator build/docs-sdk/Debug/ignite-check.exe
build/docs-venv/Scripts/python tools/ignite.py run build/thermometer.ignit --scenario examples/thermometer-service/scenario.json --runner build/docs-sdk/Debug/ignite-run.exe --factory build/docs-sdk/generated/factory --image build/thermometer.ppm
```

Scenario `permission` steps are a **trusted test driver**, not an application grant
API or automatic device consent. The scenario covers start, UI-independent service
execution, sensor revoke and stop. In Flare Simulator explicitly grant execution,
temperature and humidity, then start `worker` in Diagnostics. Closing UI leaves the
collector running; Services provides stop/revoke. Autostart needs a separate grant
and preference. The example retains six paired readings in RAM and flushes at most
once per minute. See the [service contract](BACKGROUND-SERVICES.md).

## 5. Install

Connect Flare, wait for a compatible handshake, select the `.ignit` in Ignite Hub,
wait for installation completion and explicitly grant required access. Launch UI
and service separately. On the default FlinT Spark profile the thermometer shows
`not supported`. It needs a single source for both temperature and humidity,
such as an external BME280 configured in the firmware. [Device operations](https://github.com/DeeTech-Labs/Flint-Flare/blob/main/docs/en/USER-GUIDE.md).
For `incompatible_contract` rebuild with matching SDK/firmware/factory. For permission
errors check the calling component declaration and confirmed grant. For
`resource_exhausted` check admission/budget; do not erase user data to bypass errors.

Use source/compiler from one coordinated SDK revision. Rebuild the UI+service package from the current project.json; an old binary snapshot does not substitute for corrected sources.
