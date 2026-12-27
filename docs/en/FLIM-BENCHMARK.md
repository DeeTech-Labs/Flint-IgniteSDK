# FLIM v2 and the icon cache

[Specification](FLIM.md) · [Russian](../ru/FLIM-BENCHMARK.md)

## Launcher icon reads

[`IconCache::draw`](../../src/icons.cpp) batches whole rows into a 576-byte
buffer. The table counts `fread` calls for one previously opened 48×48 icon
on a warm draw. The probe used Windows x64, MinGW GCC 15.1.0, GNU ld
`--wrap=fread` and the variants from the [package test](../../tests/test_icons.py).
The counter was reset after the first draw of each variant.

| Format | Visible area | Header | Palette | Row batches | Total |
| --- | --- | ---: | ---: | ---: | ---: |
| A4 | 48×48 | 1 | 0 | 2 | 3 |
| INDEX8 | 48×48 | 1 | 1 | 4 | 6 |
| RGB565+A8 | 48×48 | 1 | 0 | 12 | 13 |
| RGB565+A8 | 48×7 starting at zero-based row 12 | 1 | 0 | 2 | 3 |

For the first full draw, validating all pixels adds one pass over the row
batches. The header and palette are read once per `draw` call. This gives a
calculated 5 FLIM reads for A4, 10 for INDEX8 and 25 for RGB565+A8. These
counts exclude catalog lookup, file opening, package index reads and package
SHA-256 verification. The `fread` count does not measure physical flash
operations or SPI transfers.

## Memory

| Size in bytes | Windows x64 | ESP32-S3 |
| --- | ---: | ---: |
| `sizeof(FlimDecoder)` | 56 | 36 |
| `sizeof(IconCache)` | 1632 | 1440 |
| `sizeof(ResourceManager)` | 6176 | 6136 |
| `sizeof(FlintRender::Scene)` | 1360 | 1360 |

The compile-time `sizeof` probes used MinGW GCC 15.1.0 Debug on Windows and
Xtensa GCC 15.2.0 with picolibc for ESP32-S3. `ResourceManager` includes the
decoder and its shared 4096-byte glyph buffer. Eight path and variant ID entries
increased `IconCache` by 448 bytes on Windows x64 and 352 bytes on ESP32-S3.
Its size excludes dynamic string storage, Core's separate catalog entries and
file buffers for the six slots.

With ESP-IDF 6.1 and `-Os -fstack-usage` the compiler reported a static stack
frame of 704 bytes for `IconCache::draw`. That already includes the 576-byte
local buffer. Nested calls need additional stack space. Measure peak stack
and heap use on the device while opening packages and scrolling the catalog.

## Standalone file decoding

The [script](../../tools/benchmark_icons.py) prepares the monitor from the
[sample project](../../examples/icons/main.png), an antialiased ring and an
RGBA gradient. A4 uses an alpha mask. INDEX8 uses 88, 95 and 256 palette entries
respectively.

[`flim_tests`](../../tests/flim.cpp) opens each file once with stdio buffering
disabled and feeds the decoder directly, bypassing `IconCache`. Validation
includes `open` and `validate`. Drawing includes `open` and `draw` for the
entire 48×48 icon. Both operations read the header and any palette.

Each time in microseconds is the median of five runs. Each run averages 200
iterations per operation with a warm OS file cache. The host used Windows x64,
an AMD Ryzen 7 5700X, MinGW GCC 15.1.0 Debug, Python 3.14.10 and Pillow 13.0.0.
These results do not predict time to first launcher display on ESP32-S3.

| Sample | Format | Bytes | Validate, µs | Draw, µs |
| --- | --- | ---: | ---: | ---: |
| monitor | A4 | 1168 | 131.1 | 188.0 |
| monitor | INDEX8 | 2584 | 112.5 | 140.5 |
| monitor | RGB565+A8 | 6928 | 130.4 | 134.0 |
| ring | A4 | 1168 | 119.2 | 116.4 |
| ring | INDEX8 | 2605 | 108.6 | 141.4 |
| ring | RGB565+A8 | 6928 | 112.3 | 110.0 |
| gradient | A4 | 1168 | 82.7 | 139.4 |
| gradient | INDEX8 | 3088 | 87.9 | 168.6 |
| gradient | RGB565+A8 | 6928 | 78.4 | 145.1 |

## Reproduction

From the SDK root with Pillow, Ninja and a C++20 compiler installed, run

```sh
cmake -S . -B build/docs-sdk -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/docs-sdk --target flim_tests icon_tests launcher_icon_tests --parallel 2
ctest --test-dir build/docs-sdk -R "^(flim_decoder|app_icons|launcher_icons)$" --output-on-failure
python tools/benchmark_icons.py build/docs-sdk/flim_tests.exe build/docs-sdk/icon-bench
```

On Linux and macOS omit `.exe`. Repeat the last command five times for medians.
It prints decoder timings and host sizes for `FlimDecoder` and `IconCache`.
Counting `fread` calls requires a separate instrumented build with a wrapper
around `fread`.
