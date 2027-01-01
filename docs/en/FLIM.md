# FLIM v2 and Ignite icons

[Canonical Russian specification](../ru/FLIM.md)

Development revision `0x20261115` accepts FLM3 manifests and FLIM v2 only. Rebuild all packages and consumers; no legacy decoder is provided. PNG/SVG conversion, sizing and quantization run on the host.

All integers are little-endian. The 16-byte header contains magic `FLIM` at 0, u8 version 2 at 4, u8 representation at 5, u16 width at 6, u16 height at 8, u16 paletteCount at 10, zero u32 reserved at 12. Dimensions are 1…320. Rows run top-to-bottom, pixels left-to-right, without compression or alignment.

| Representation | Palette | Row |
| --- | --- | --- |
| A4=1 | none | ceil(width/2) bytes; even x in high nibble; unused low nibble of each odd-width row is zero |
| INDEX8=2 | 1…256 RGB565 u16/A8 u8 triples immediately after header | width u8 indices, each below paletteCount |
| RGB565+A8=3 | none | width consecutive RGB565 u16/A8 u8 triples |

Exact length is `16+3*paletteCount+stride*height`. RGB565 uses R5/G6/B5. Alpha is straight, A4 expands by 17. Alpha 0 skips the pixel, 255 directly writes; intermediate channels use `(src*a+dst*(255-a)+127)/255` in RGB565 code values, reading the actual canvas including byte-swapped storage. A4 uses the drawing color. Invalid types, sizes, indices, padding, lengths and truncations fail safely.

Project `icons` optionally references resource IDs `main`, `mask`, `light`, `dark`. If any variant exists, main is required. Each icon must be 48×48; mask must be A4, other variants colored. FLM3 appends these four u32 IDs after components, always including zero for absent entries. Native manifest validation checks references; invalid image contents produce the default launcher icon. A broken package hash still rejects installation.

Theme `appearance=light|dark` defaults to light; `icons=normal|themed` defaults to normal. Normal selects light/dark if declared, otherwise main. Themed selects mask, otherwise main. Invalid/unavailable selected resources fall back to the default icon. Mask tint is semantic `accent`; no color inversion occurs. Themes also expose surface/pressed/muted/background/text RGB565 colors.

The compiler stores the icon inside the app's `.ignit` file. For example,
[Timer](../../examples/timer/project.json) maps `main` to resource 100
(`icon.png`, INDEX8) and `mask` to 101 (`mask.png`, A4). To change the
artwork, rebuild and update the app. The watch needs only the package.

The [Apps list](UI-LAYOUT.md) displays four 56 px rows starting at y=8.
The 48×48 icon starts at x=24, four pixels below the top of the row.
The UTF-8 label starts at x=84 and has up to 164 px of space.
[Compare the two icon modes](icons.png) on a 280×240 canvas.

Scene kind 7 is `CatalogIcon` (`catalog_icon`). Its `extra` is the catalog index
plus one. Zero selects the default icon. It requires unscoped `packages.list`
and `CapInteractiveUi`. `ignite.set(ui.icon, 'catalog', index)` accepts 0…65534.
`ignite.catalog(index)` returns `name, target, error`. `Scene.resourceRevision`
is derived in RAM and is not serialized.

See [the complete project](../../examples/icons/project.json) for main and mask
resources. The [FLM3 migration guide](BACKGROUND-SERVICES.md) covers package
and component declarations.

## Converter

```sh
python tools/flim.py examples/icons/main.png build/docs-sdk/icon.flim --representation INDEX8 --size 48 48 --colors 256 --preview build/docs-sdk/quantized.png
python tools/flim.py examples/icons/mask.png build/docs-sdk/mask.flim --representation A4 --mask alpha --size 48 48
python tools/compile_ignite.py examples/icons/project.json build/docs-sdk/icons.ignit
```

Image resources accept `representation`, `size`, `colors` and `mask`. Remove `preview` from `resources` in `project.json`. The schema and compiler reject this field. To inspect the converted image, run `flim.py --preview` separately with the same conversion settings and a distinct output path inside the working directory.

Pillow handles rasters and Lanczos sizing with alpha. Optional host CairoSVG plus system Cairo supports self-contained SVG shapes with explicit output size, excluding scripts, embedded images, external references, stylesheets, DTD, imports/base URLs. No embedded dependency is added. CairoSVG is LGPL-3.0, Cairo LGPL-2.1 or MPL-1.1; install separately or export PNG.

Default is RGB565+A8, with no automatic palette loss. Explicit INDEX8 preserves exact RGB565/A8 pairs when possible, otherwise uses Pillow RGBA FASTOCTREE without dithering, up to 1…256 colors. Different alpha values consume palette entries. The converter reports dimensions, format, bytes and composite RMSE over black/white backgrounds; inspect the actual quantized PNG preview and choose RGB565+A8 if needed. A4 requires explicit alpha or luminance-times-alpha masking.

## Memory and flash I/O

The [launcher](../../system/scripts/launcher.lua) reuses five rows. Four are visible at rest.
During scrolling, the first and last rows can be partially visible.
[Core](../../src/core.cpp) keeps names, launch targets and roles for eight
adjacent entries. While visiting the catalog, Core
passes package paths and icon variant IDs to [IconCache](../../src/icons.cpp).
If these hints are missing, a single `PackageManager::visit` resolves the
requested entry and up to seven following entries. A package can contribute
multiple components.

`IconCache` has eight path and ID entries and six `File/Package/View` slots.
By default it opens the selected file on draw with stdio buffering disabled.
Long paths, names, targets and open files can require additional memory.
Neither decoded images nor complete packages persist in the cache.

After the first built-in clock scene, the owner thread may call
`Core::prewarmLauncherIcon()` between frames. With `system_ui` and
`read_only_factory`, Core makes up to two attempts per Core instance, starting
from the first visible row of Apps. Each call returning true consumes one attempt, including a miss.
The host checks input and deadlines before each call. The call is synchronous
and schedules no wake. It uses an existing catalog entry and a free slot,
skips user packages and factory packages over 16 KiB, and leaves failed loads
available for a normal retry. The size limit bounds package verification,
not elapsed time or total bytes read.

- On first opening a slot, the SDK verifies the package, checks the icon's
  format and dimensions, and validates all rows including those outside the
  clip. When opened on draw, validation and drawing share one `FlimDecoder::open` call.
- On a warm draw, `File::unchanged` checks file metadata. The SDK rereads the
  FLIM header, palette and visible pixel data. A hit avoids rehashing the package.
- When the same built-in launcher takes over its preview on an immutable
  factory volume, it can keep the validated icon slots. The next draw still
  checks theme, catalog revision and file metadata. Failed slots are retried.
- Across other runtime changes, Core keeps only valid slots from a factory
  declared immutable by `Platform::read_only_factory`. User packages, failed
  entries and mutable factory files reopen on demand. File metadata is still
  checked on every hit. Changing `appearance` or `icons` closes all slots
  while retaining the paths and IDs. A catalog revision change or
  `IconCache::clear` invalidates both levels. Core closes files before package
  mutations. Direct `PackageManager` callers must do the same.
- If a previously usable resource fails, the SDK paints the default icon and
  advances the cache generation. Core includes it in `Scene.resourceRevision`
  and requests a full frame even after a clipped repaint.

[FlimDecoder](../../src/flim.cpp) uses up to 960 bytes for one row and 768 for
the palette within the existing 4096-byte `ResourceManager` glyph buffer.
Drawing and prewarming each use a 576-byte stack buffer for consecutive rows.
For 48×48 icons it fits 24 A4, 12 INDEX8 or 4 RGB565+A8 rows. When clipping
horizontally, the SDK reads each group in one block from the first required
byte to the last. Reading the gaps between visible spans trades extra bytes for
fewer file reads on narrow strips. A4 spans round out to whole bytes.
Warm reads stop on the last visible row. The decoder closes its borrowed source
before the read context expires.

| 48×48 format | FLIM bytes including header | Warm reads for all 48 rows, including partial rows |
| --- | ---: | ---: |
| A4 | 1168 | 3 |
| INDEX8 | 2320 + 3×N, up to 3088 | 6 |
| RGB565+A8 | 6928 | 13 |

`N` is the palette entry count. Reads through `Package::View` include the header
and palette. Standalone decoding outside `IconCache` still reads one row at a time.

## Tests and measurements

- `flim_decoder` covers formats, alpha blending, odd widths, palettes, malformed
  inputs, clipping and both canvas byte orders.
- `app_icons` covers variants, path reuse, theme and generation changes, clipping,
  fallback and package integrity.
- `launcher_icons` covers 120 apps, long IDs, labels and navigation. Preview
  without Core and catalog access draws the default icon for `CatalogIcon`.

[Measurements, methodology and reproduction commands](FLIM-BENCHMARK.md)
separate cache reads, host decoder timings and ESP32-S3 object sizes.
