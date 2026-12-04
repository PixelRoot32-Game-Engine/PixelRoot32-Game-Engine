# render_baseline_probe — render-path baseline (P1 vs P4)

Answers one question with numbers: **where does a frame's time actually go on the
target boards**, so the choice between a partial present (P1) and a static-layer
snapshot (P4) is made from data instead of from the shape of the code.

It drives the shipping render path with three fixed scenes and prints one CSV
row per second. It adds no rendering path of its own.

```
pio run -e esp32dev -t upload --upload-port /dev/cu.usbserial-XXXX
pio device monitor -b 115200 | grep 'scene=' > baseline.csv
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
single frame. `*` timings are microseconds. The engine's logger formats into a
256 byte buffer, so the names are abbreviated to keep a row inside it.

| Column | Meaning |
|--------|---------|
| `scene` | `still`, `scroll` or `iso` |
| `frames`, `fps` | Frames counted in the window and the resulting rate |
| `upd` | Input plus scene update. Outside the render path: reported so the frame can be reconciled |
| `evt` | `DrawSurface::processEvents()` |
| `draw` | `Engine::draw()`: `beginFrame` + scene draw + transition + overlay |
| `clr` | The part of `draw` spent inside `Renderer::beginFrame` clearing, or selectively restoring, the framebuffer |
| `dwork` | `draw - clr`: what actually drawing cost. **This is P4's ceiling** — a snapshot can remove at most this much, and only for the frames it restores |
| `pres` | Wall time of `DrawSurface::present()` |
| `btot` | Wall time inside `sendBufferScaled()` |
| `bsetup` | `startWrite()` + `setAddrWindow()` |
| `bscale` | 8bpp → RGB565/RGB444 line assembly (CPU, overlaps DMA) |
| `bpush` | `pushPixelsDMA()` submission |
| `bwait` | `dmaWait()`. **This is the bus-bound signal**: when it approaches the theoretical transfer time, the panel is the limit |
| `bend` | `endWrite()` |
| `bbytes` | Bytes pushed this frame. 115 200 at 320×240 in 12-bit RGB444; 153 600 in RGB565 |
| `dirty` | Cells touched by the previous frame ÷ cells in the grid, averaged over the window weighted by cells. **This is P1's opportunity**: the fraction of the panel a partial present would skip |
| `dm`, `dc` | The same two counts, absolute (1200 cells at 320×240 with 8×8 cells) |
| `sfr` | Frames drawn since the scene started, warm-up included |

`bwait` and `bend` carry the *previous* frame's deferred DMA tail,
because the driver leaves the last block in flight and flushes it at the top of
the next call. Over a window this keeps the averages comparable; a single row's
wait/end pair belongs to its predecessor. That is the driver's documented
behaviour, not a probe artefact.

## Reading the result

The panel's ceiling is arithmetic, not measurement: 320×240 at 12 bit is 480 B
per line, 115 200 B per frame, at 55 MHz ≈ **16 760 µs**, i.e. 59.7 FPS. So:

- **`bbytes` = 115 200 and `bwait` ≈ 16 000+** → the frame is wire-bound.
  CPU work can be removed for free and FPS will not move. Only fewer bytes
  (12-bit colour) or fewer pushed bytes per frame (a partial present) raises the
  ceiling. That is P1's territory.
- **`dirty` < ~0.5 in the scene you care about, with `pres` a large
  share of the frame** → a partial present has real headroom: the bus cost that
  the bus cost that
  survives is roughly `bbytes × dirty` (bands, not cells, so treat it as
  a lower bound on what is left, not a promise).
- **`dirty` > ~0.8** → P1 buys nothing *in that scene*; the whole panel
  changes anyway. This is what `scroll` is for: it is the control case that says
  "not here".
- **`dwork` large and `dirty` low in `iso`** → P4 has a real target
  (it can only ever save `dwork`, minus the restore copy) and the decision
  is about DRAM, not speed: the snapshot costs another full logical framebuffer
  (~76 KB at 320×240), which does not coexist with `StaticLayerSnapshot`.

If both look attractive, prefer the one whose ceiling it changes: P1 removes bus
bytes (a hard wall); P4 removes CPU work that the deferred DMA has partly hidden
already. The rows say which wall you are hitting — this table is only how to read
them.

## What it does not measure

- **Nothing about accuracy.** It prints timings; it does not check pixels. A
  change that makes the image wrong can still make the numbers look good.
- **The frame-skip path.** Scenes here always redraw, so `shouldRedrawFramebuffer()
  == false` frames (and the deferred-DMA flush they trigger) never appear.
- **12-bit colour.** The env ships the board's RGB444 wire format. Build with
  `-DPIXELROOT32_TFT_12BIT_COLOR=0` to compare: `bbytes` reads 153 600 and the
  ceiling drops to ~44.8 FPS.
- **Audio and game logic.** They are compiled out so `update_us` is the probe's own
  scene switch. A real game's `update` adds to the frame; it does not change the
  bus or the dirty ratio.
- **Other panels.** The pin map, `SPI_FREQUENCY=55000000` and the 12-bit wire
  format are the `f1_race` ILI9341 240×320 wiring (rotation 3, so the canvas the
  game draws to is 320×240). A different panel changes both numbers.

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

Output goes through the engine's logger (`core/Log.h`), never a raw `Serial`
call, which is what keeps the probe working on native builds too. Rows are
`LogLevel::Profiling` lines, so they arrive with a `[PROFILING] ` prefix, and the
env defines `PIXELROOT32_DEBUG_MODE` because `log()` is a compile-time no-op
without it.

```
[INFO] # render_baseline_probe chip=ESP32-D0WD-V3 rev=301 mhz=240
[INFO] # panel=320x240 logical=320x240 rotation=3
[INFO] # dirty_regions=1 lines_per_block=60 twelve_bit=1
[INFO] # spi_hz=55000000
[INFO] # scene_seconds=15 warmup_ms=2000
[INFO] # one row per second; filter with: grep 'scene='
[INFO] # scene=scroll start t=17040ms
[PROFILING] scene=scroll frames=41 fps=41.0 upd=6 evt=1 draw=9104 clr=3102 dwork=6002 pres=23110 btot=23044 ... dirty=0.998 dm=1200 dc=1200 sfr=494
```

The engine's own profiler lines (`[Engine] FPS: ...`, `[Engine] Heartbeat...`)
are interleaved on the same port; `grep 'scene='` keeps only the CSV.
