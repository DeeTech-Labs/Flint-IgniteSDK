# Calculator for FlinT Spark

[Index](INDEX.md) · [Русский](../ru/CALCULATOR.md)

Install the `flint.calculator` package through Ignite Hub in Flare and open
**Calculator** from Apps. It runs locally and starts at zero on each launch.

![Spark simulator showing 12.5 × 4 being entered](../../examples/calculator/preview.png)

## Using the keypad

Enter `12.5`, tap `×`, then `4` and `=`. The display shows **50**.
A key takes effect when you lift your finger. Slide off the key before
releasing to cancel the tap.

- **Decimal point** starts the fractional part. You can start with a point, as in `.5`.
- **±** changes the sign. To subtract a negative number, enter `7 − ± 2 =`
  to get **9**.
- **⌫** removes the last digit or point. Immediately after selecting an
  operator it cancels that selection. **C** clears the whole calculation.
- The selected operator stays highlighted. You can change it before entering
  the second number. Operations run from left to right, so `2 + 3 × 4 =` gives **20**.
- After **=**, select an operator to continue with the result or enter a digit
  to start over. Swipe up from the bottom edge to return to the clock.

## Precision and errors

You can enter up to eight digits before the point and five after it. Extra
digits and repeated points are ignored. Each operation rounds to the nearest
0.00001, with ties rounded away from zero. The next operation uses the displayed
value. For example, `2 ÷ 3 =` gives **0.66667**.

**Overflow** means the result exceeds `99999999.99999` in magnitude.
A zero divisor displays **Division by zero**. Tap **C** or enter a new number
to recover from either error.

## Building and checking on a computer

Set up the [SDK with Lua and Pillow](APP-QUICKSTART.md). Run these commands
from the repository root for a Linux build in `build/debug`.

```sh
mkdir -p temp
export TMPDIR="$PWD/temp"
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug --target ignite-check ignite-run calculator_tests --parallel 1
python3 tools/ignite.py build examples/calculator/project.json build/calculator.ignit --validator build/debug/ignite-check
python3 tools/ignite.py run build/calculator.ignit --runner build/debug/ignite-run --scenario examples/calculator/scenario.json --image build/calculator.ppm
ctest --test-dir build/debug -R '^calculator$' --output-on-failure
```

Choose `build/calculator.ignit` for installation. The CLI scenario checks launch,
suspend and resume. The [keypad test](../../tests/test_calculator.py) sends
coordinates through Core and saves frames to `build/debug/calculator-previews/`.
The illustration above is frame `22.ppm` saved as PNG. Physical touch response
and readability on the device require separate checks.

The [project](../../examples/calculator/project.json) uses a
[Lato subset](../../examples/calculator/Lato-LICENSE.txt) for digits and symbols.
The [Lua code](../../examples/calculator/main.lua) stores values in hundred-thousandths.
The `time.timer.create` permission lets `ignite.schedule(0)` disable periodic updates.
