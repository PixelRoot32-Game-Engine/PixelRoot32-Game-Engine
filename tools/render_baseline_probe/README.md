# render_baseline_probe — render-path baseline (P1 vs P4)

Answers one question with numbers: **where does a frame's time actually go on the
target boards**, so the choice between a partial present (P1) and a static-layer
snapshot (P4) is made from data instead of from the shape of the code.

It drives the shipping render path with three fixed scenes and prints one CSV
row per second. It adds no rendering path of its own.

```
pio run -e esp32dev -t upload --upload-port /dev/cu.usbserial-XXXX
pio device monitor -b 115200 | grep '^scene=' > baseline.csv
```

Repeat per board (`esp32dev`, `esp32s3`) and keep one file per board.

## The three scenes

The probe cycles through them every `RUN_MODE_SECONDS` (15 s by default) and
suppresses the first `RUN_WARMUP_MS` (2 s) after each switch, while the dirty
grid, palette LUT and caches settle.

| Scene | What is drawn | What it isolates |
|-------|---------------|------------------|
| `still` | 30×15 tilemap (480×240 world) at a fixed camera plus three 16×16 sprites moving over it | The dominant case in a real game: a mostly static screen. The dirty grid covers only the sprites, so this is where a partial present has the most to save |
| `scroll` | The same world with the camera panning 3 px/frame | The opposite case. Every pixel of the framebuffer changes every frame, so `dirty_ratio` → 1.0 and a partial present has nothing left to skip |
| `iso` | A 15×15 isometric room drawn sprite-per-cell (225 `drawSprite` calls of 4bpp diamond tiles) plus one moving 4bpp sprite, camera locked | The expensive static layer. Nothing about the content changes, but it is entirely rebuilt every frame: this is the workload `StaticLayerSnapshot` (P4) exists for |

`iso` is the `iso_dungeon` pattern (sprite-per-cell floor, no `drawTileMap`)
scaled from 7×7 to 15×15 so the draw cost dominates instead of disappearing into
noise. The tiles are generated at `init()`, so the probe carries no assets.

## Columns

Every row is an average over the window (about one second of frames), not a
single frame. `*_us` are microseconds.

| Column | Meaning |
|--------|---------|
| `scene` | `still`, `scroll` or `iso` |
| `frames`, `fps` | Frames counted in the window and the resulting rate |
| `update_us` | Input plus scene update. Outside the render path: reported so the frame can be reconciled |
| `events_us` | `DrawSurface::processEvents()` |
| `draw_us` | `Engine::draw()`: `beginFrame` + scene draw + transition + overlay |
| `clear_us` | The part of `draw_us` spent inside `Renderer::beginFrame` clearing, or selectively restoring, the framebuffer |
| `drawwork_us` | `draw_us - clear_us`: what actually drawing cost. **This is P4's ceiling** — a snapshot can remove at most this much, and only for the frames it restores |
| `present_us` | Wall time of `DrawSurface::present()` |
| `bus_total_us` | Wall time inside `sendBufferScaled()` |
| `bus_setup_us` | `startWrite()` + `setAddrWindow()` |
| `bus_scale_us` | 8bpp → RGB565/RGB444 line assembly (CPU, overlaps DMA) |
| `bus_push_us` | `pushPixelsDMA()` submission |
| `bus_wait_us` | `dmaWait()`. **This is the bus-bound signal**: when it approaches the theoretical transfer time, the panel is the limit |
| `bus_end_us` | `endWrite()` |
| `bus_bytes` | Bytes pushed this frame. 115 200 at 240×240 RGB565; 86 400 with `PIXELROOT32_TFT_12BIT_COLOR=1` |
| `dirty_ratio` | Cells touched by the previous frame ÷ cells in the grid, averaged over the window weighted by cells. **This is P1's opportunity**: the fraction of the panel a partial present would skip |
| `dirty_marked`, `dirty_cells` | The same two counts, absolute (900 cells at 240×240 with 8×8 cells) |

`bus_wait_us` and `bus_end_us` carry the *previous* frame's deferred DMA tail,
because the driver leaves the last block in flight and flushes it at the top of
the next call. Over a window this keeps the averages comparable; a single row's
wait/end pair belongs to its predecessor. That is the driver's documented
behaviour, not a probe artefact.

## Reading the result

The panel's ceiling is arithmetic, not measurement: 240×240×2 bytes = 115 200 B
at 40 MHz ≈ **23 040 µs**, i.e. 43.4 FPS. So:

- **`bus_bytes` = 115 200 and `bus_wait_us` ≈ 20 000+** → the frame is wire-bound.
  CPU work can be removed for free and FPS will not move. Only fewer bytes
  (12-bit colour) or fewer pushed bytes per frame (a partial present) raises the
  ceiling. That is P1's territory.
- **`dirty_ratio` < ~0.5 in the scene you care about, with `present_us` a large
  share of the frame** → a partial present has real headroom: the bus cost that
  survives is roughly `bus_bytes × dirty_ratio` (bands, not cells, so treat it as
  a lower bound on what is left, not a promise).
- **`dirty_ratio` > ~0.8** → P1 buys nothing *in that scene*; the whole panel
  changes anyway. This is what `scroll` is for: it is the control case that says
  "not here".
- **`drawwork_us` large and `dirty_ratio` low in `iso`** → P4 has a real target
  (it can only ever save `drawwork_us`, minus the restore copy) and the decision
  is about DRAM, not speed: the snapshot costs another full logical framebuffer
  (~57 KB at 240×240), which does not coexist with `StaticLayerSnapshot`.

If both look attractive, prefer the one whose ceiling it changes: P1 removes bus
bytes (a hard wall); P4 removes CPU work that the deferred DMA has partly hidden
already. The rows say which wall you are hitting — this table is only how to read
them.

## What it does not measure

- **Nothing about accuracy.** It prints timings; it does not check pixels. A
  change that makes the image wrong can still make the numbers look good.
- **The frame-skip path.** Scenes here always redraw, so `shouldRedrawFramebuffer()
  == false` frames (and the deferred-DMA flush they trigger) never appear.
- **12-bit colour.** The env ships RGB565. Add `-D PIXELROOT32_TFT_12BIT_COLOR=1`
  to measure it; `bus_bytes` should read 86 400 and the ceiling 57.9 FPS.
- **Audio and game logic.** They are compiled out so `update_us` is the probe's own
  scene switch. A real game's `update` adds to the frame; it does not change the
  bus or the dirty ratio.
- **Other panels.** The pin map and `SPI_FREQUENCY=40000000` are the project's
  `esp32_dev_ST7789` wiring. A different panel changes both numbers.

## How the telemetry is wired

The probe reads `pixelroot32::core::telemetry` (`include/core/RenderTelemetry.h`),
enabled by `-D PIXELROOT32_ENABLE_RENDER_TELEMETRY=1`:

| Field group | Filled by |
|-------------|-----------|
| `updateUs`, `eventsUs`, `drawUs`, `presentUs` | `Engine::run()`, reusing the profiler's four `micros()` marks |
| `clearUs`, dirty counts | `Renderer::beginFrame()` |
| `bus*Us`, `busBytes` | `TFT_eSPI_Drawer::sendBufferScaled()` |

With the flag off the module is not referenced by anything and
`-ffunction-sections -Wl,--gc-sections` drops it: no RAM, no flash, no per-frame
work. `PIXELROOT32_ENABLE_PROFILING` is on in this env as well, because the
engine's own one-second logs are the cross-check for these rows; both flags share
the same marks rather than reading the clock twice.

## Output shape

```
# render_baseline_probe chip=ESP32-D0WD-V3 rev=3 mhz=240
# panel=240x240 logical=240x240 rotation=0
# dirty_regions=1 lines_per_block=60 twelve_bit=0
# spi_hz=40000000
# scene_seconds=15 warmup_ms=2000
# one row per second; filter with: grep '^scene='
# scene=scroll start t=17040ms
scene=scroll frames=41 fps=41.0 update_us=6 events_us=1 draw_us=9104 clear_us=3102 drawwork_us=6002 present_us=23110 bus_total_us=23044 ... dirty_ratio=0.998 ...
```

The engine's own profiler lines (`[Engine]`, `[TFT sendBufferScaled ...]`) are
interleaved on the same port; `grep '^scene='` keeps only the CSV.
