# render_baseline_probe — render-path baseline (P1 vs P4)

Answers one question with numbers: **where does a frame's time actually go on the
target boards**, so the choice between a partial present (P1) and a static-layer
snapshot (P4) is made from data instead of from the shape of the code.

It drives the shipping render path with four fixed scenes and prints one CSV
row per second. It adds no rendering path of its own.

```
pio run -e esp32dev -t upload --upload-port <port>          # classic, partial present on
pio run -e esp32dev_pp_off -t upload --upload-port <port>   # classic, partial present off
pio run -e esp32s3 -t upload --upload-port <port>           # S3, partial present on
pio run -e esp32s3_pp_off -t upload --upload-port <port>    # S3, partial present off
pio device monitor -b 115200 | grep 'scene=' > baseline.csv
```

Repeat per board (`esp32dev`, `esp32s3`) and keep one file per board.
`esp32dev_pp_off` and `esp32s3_pp_off` are the board twins with
`PIXELROOT32_ENABLE_PARTIAL_PRESENT=0`, for the two-pass comparison.

## The four scenes

The probe cycles through them every `RUN_MODE_SECONDS` (15 s by default) and
suppresses the first `RUN_WARMUP_MS` (2 s) after each switch, while the dirty
grid, palette LUT and caches settle.

| Scene | What is drawn | What it isolates |
|-------|---------------|------------------|
| `still` | 30×15 tilemap (480×240 world) at a fixed camera plus three 16×16 sprites moving over it | The dominant case in a real game: a mostly static screen. The dirty grid covers only the sprites, so this is where a partial present has the most to save |
| `scroll` | The same world with the camera panning 3 px/frame | The opposite case. Every pixel of the framebuffer changes every frame, so `dirty_ratio` → 1.0 and a partial present has nothing left to skip |
| `iso` | A 15×15 isometric room drawn sprite-per-cell (225 `drawSprite` calls of 4bpp diamond tiles) plus one moving 4bpp sprite, camera locked. On a panel narrower than 224 px the room is cut to what fits (8×8 on 128×128) | The expensive static layer. Nothing about the content changes, but it is entirely rebuilt every frame: this is the workload `StaticLayerSnapshot` (P4) exists for |
| `static_rebuild` | A 30×15 4bpp tilemap (480×240 world, fully opaque) drawn through `StaticTilemapLayerCache` plus one 1bpp sprite; the camera pans 3 px/frame so the cache rebuilds every frame | The cost of the `staticLayerDrawnThisFrame_` guard: a rebuilt static layer sets it, so `presentPartial()` refuses bands and presents the full frame even though `dirty` only marks the sprite |

`iso` is the `iso_dungeon` pattern (sprite-per-cell floor, no `drawTileMap`)
scaled from 7×7 to 15×15 so the draw cost dominates instead of disappearing into
noise. The tiles are generated at `init()`, so the probe carries no assets.

## Columns

Every row is an average over the window (about one second of frames), not a
single frame. `*` timings are microseconds. The engine's logger formats into a
256 byte buffer, so the names are abbreviated to keep a row inside it.

| Column | Meaning |
|--------|---------|
| `scene` | `still`, `scroll`, `iso` or `static_rebuild` |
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
| `band`, `full` | Frames in this window presented by row bands and by the full window. One of the two equals `frames` |
| `sfr` | Frames drawn since the scene started, warm-up included |

A scene switch also logs one summary line,
`# scene=<name> done banded=<n> full=<n>`, with the counts since warm-up ended
(the warm-up frames are not counted, as in the rows).

`bwait` and `bend` carry the *previous* frame's deferred DMA tail,
because the driver leaves the last block in flight and flushes it at the top of
the next call. Over a window this keeps the averages comparable; a single row's
wait/end pair belongs to its predecessor. That is the driver's documented
behaviour, not a probe artefact.

## Reading the result

The panel's ceiling is arithmetic, not measurement. Each env drives a different
display, so each has its own:

| Env | Panel | Wire format | Bytes/frame | SPI | Ceiling |
|-----|-------|-------------|-------------|-----|---------|
| `esp32dev` | ILI9341 240×320, rotation 3 (320×240 canvas) | 12-bit RGB444 | 115 200 | 55 MHz | ≈ 16 760 µs, 59.7 FPS |
| `esp32s3` | ST7735 128×128 | RGB565 | 32 768 | 40 MHz | ≈ 6 554 µs, 152.6 FPS |

So:

- **`bwait` approaching that env's ceiling above** → the frame is wire-bound.
  CPU work can be removed for free and FPS will not move. Only fewer bytes
  (12-bit colour) or fewer pushed bytes per frame (a partial present) raises
  the ceiling. That is P1's territory.
- **`dirty` < ~0.5 in the scene you care about, with `pres` a large
  share of the frame** → a partial present has real headroom: the bus cost that
  survives is roughly `bbytes × dirty` (bands, not cells, so treat it as
  a lower bound on what is left, not a promise).
- **`dirty` > ~0.8** → P1 buys nothing *in that scene*; the whole panel
  changes anyway. This is what `scroll` is for: it is the control case that says
  "not here".
- **`dwork` large and `dirty` low in `iso`** → P4 has a real target
  (it can only ever save `dwork`, minus the restore copy) and the decision
  is about DRAM, not speed: the snapshot costs another full logical framebuffer
  (~76 KB at 320×240, ~16 KB at 128×128).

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
- **The same panel on both boards.** They are different displays and the
  scenes follow the canvas: on 128×128 the 15×15 isometric room does not fit
  (it needs 224 px of width), so it is cut to 8×8 cells and centred, and the
  still scene's three rows are compressed into 128 px. `iso` therefore compares
  per-cell cost and coverage, not totals. `bbytes` and the ceiling differ per
  env by construction (see the table above).
- **The panel pins and toolchain are per env.** `[env:esp32dev]` is the
  `f1_race` ILI9341 240×320 wiring at 12 bit; `[env:esp32s3]` is
  `getting_started/hello_world`'s ST7735 128×128 on HSPI at 40 MHz, including
  its pinned core (2.0.14) and platform, because DMA on the S3 freezes on newer
  cores.

## Recorded runs

Averages per scene, one window per second, from `src/main.cpp`'s rows:

| Board | Scene | fps | draw | dwork | pres | bwait | bbytes | dirty |
|-------|-------|-----|------|-------|------|-------|--------|-------|
| ESP32-D0WD-V3 @240 | `still` | 35.5 | 2004 | 1890 | 23 425 | 15 741 | 115 200 | 0.21 |
| ESP32-D0WD-V3 @240 | `scroll` | 29.9 | 9947 | 9765 | 19 974 | 12 190 | 115 200 | 1.00 |
| ESP32-D0WD-V3 @240 | `iso` | 31.1 | 9061 | 8914 | 19 961 | 12 188 | 115 200 | 0.25 |
| ESP32-S3 @240 | `still` | 144.7 | 96 | 80 | 6794 | 6188 | 32 768 | 0.038 |
| ESP32-S3 @240 | `scroll` | 117.9 | 1965 | 1907 | 6498 | 5890 | 32 768 | 1.000 |
| ESP32-S3 @240 | `iso` | 116.3 | 2076 | 2025 | 6498 | 5891 | 32 768 | 0.407 |

Both boards are wire-bound in `still` (`pres` is 83 % of the frame on the
classic board and 98 % on the S3, at 95 % of its 6 554 µs ceiling), and in
neither does CPU work survive as the dominant term. The rows are what P1 is
read from; see the analysis write-up for the decision.

## Partial present (P1) on the same rows

The envs build with `-D PIXELROOT32_ENABLE_PARTIAL_PRESENT=1`, so `bbytes` is
what the frame actually pushed rather than the whole window. Same scenes, same
boards, one flag apart:

| Board | Scene | fps before | fps after | `bbytes` before | `bbytes` after | `dirty` |
|-------|-------|-----------|-----------|-----------------|----------------|---------|
| ESP32-D0WD-V3 | `still` | 35.5 | 64.2 | 115 200 | 53 760 | 0.21 |
| ESP32-D0WD-V3 | `scroll` | 29.9 | 31.2 | 115 200 | 115 200 | 1.00 |
| ESP32-D0WD-V3 | `iso` | 31.1 | 42.1 | 115 200 | 65 280 | 0.25 |
| ESP32-S3 | `still` | 144.7 | 565.5 | 32 768 | 7 405 | 0.038 |
| ESP32-S3 | `scroll` | 117.9 | 110.7 | 32 768 | 32 768 | 1.00 |
| ESP32-S3 | `iso` | 116.3 | 178.0 | 32 768 | 20 480 | 0.407 |

`bbytes` falls by the rows the bands cover, not by `dirty`: a band is the full
width, so three sprites on three different rows cost three strips even though
they touch 4% of the cells. That is the gap between `dirty` and the byte count,
and it is why `iso` (25% of cells, but spread over most rows) gains less than
`still`. `scroll` is unchanged by construction - every row is dirty - which is
the check that the flag is not simply skipping work.

## Static-rebuild scene (guard cost)

The `static_rebuild` scene answers what the `staticLayerDrawnThisFrame_` guard
costs when a `StaticTilemapLayerCache` is valid and the camera moves every
frame: the cache misses and redraws its static layer every frame, every
`drawTileMap(..., LayerType::Static)` call sets the guard, and
`presentPartial()` falls back to the full frame. `scroll` is the full-frame
reference on the same run.

The cache needs `logicalWidth × logicalHeight` bytes (76,800 B at 320×240,
16,384 B at 128×128). On the classic board that allocation **fails after
`Engine::init()`** (the TFT sprite and DMA buffers fragment the heap; observed
free heap 185,608 B but no 76,800 B block). The probe therefore reserves the
cache before `Engine::init()` and logs `# static_cache alloc=1 bytes=76800`;
post-init allocation logs `alloc=0` and the scene silently falls back to
drawing without a snapshot. On the S3 the 16,384 B allocation succeeds either
way (`alloc=1`, `free_heap=346872`, `max_alloc=311284` before init;
`free_heap=296752`, `max_alloc=262132` after init).

Measured on classic ESP32-D0WD-V3 @240 MHz + ILI9341 320×240, 12-bit RGB444,
COM5, one 66 s capture per pass, steady windows only:

| Pass | Scene | fps | `draw` | `dwork` | `pres` | `bbytes` | `dirty` | band / full per window | scene total |
|------|-------|-----|--------|---------|--------|----------|---------|------------------------|-------------|
| P1 off | `scroll` | 29.4 | 10,123 | 9,937 | 23,070 | 115,200 | 1.000 | 0 / 30 | 0 / 383 |
| P1 off | `static_rebuild` | 26.3 | 13,884 | 13,841 | 23,136 | 115,200 | 0.005 | 0 / 27 | 0 / 343 |
| P1 on | `scroll` | 29.8 | 10,119 | 9,932 | 22,586 | 115,200 | 1.000 | 0 / 30 | 0 / 388 |
| P1 on | `static_rebuild` | 26.8 | 13,810 | 13,774 | 22,527 | 115,200 | 0.005 | 0 / 27 | 0 / 349 |

On the `static_rebuild` scene P1 on and off are the same full-frame path:
`bbytes` stays 115,200, all frames are full, and the fps/present difference is
comparable to the `scroll` reference drift between the two captures. The guard
removes the banding opportunity on every rebuilt frame (`dirty` 0.005, only the
sprite), which is required because the rebuilt static layer rewrote the whole
framebuffer. `dwork` is ~3.9 ms above `scroll` because the 4bpp tilemap plus
the 76,800 B cache copy are drawn every frame.

Measured on ESP32-S3 @240 MHz + ST7735 128×128 RGB565, COM8, one 66 s capture
per pass (upload reset with esptool `--after watchdog_reset`), steady windows
only. The S3 `dirty` grid is 16×16 = 256 cells:

| Pass | Scene | fps | `draw` | `dwork` | `pres` | `bbytes` | `dirty` | band / full per window | scene total |
|------|-------|-----|--------|---------|--------|----------|---------|------------------------|-------------|
| P1 off | `scroll` | 117.1 | 1,973 | 1,915 | 6,544 | 32,768 | 1.000 | 0 / 118 | 0 / 1,523 |
| P1 off | `static_rebuild` | 114.0 | 2,206 | 2,195 | 6,546 | 32,768 | 0.023 | 0 / 114 | 0 / 1,482 |
| P1 on | `scroll` | 117.0 | 1,973 | 1,914 | 6,551 | 32,768 | 1.000 | 0 / 117 | 0 / 1,522 |
| P1 on | `static_rebuild` | 114.2 | 2,198 | 2,186 | 6,540 | 32,768 | 0.023 | 0 / 115 | 0 / 1,485 |

On the S3 the guard is also inert on `static_rebuild`: `bbytes` stays 32,768,
all frames are full, and the on/off delta (fps +0.2 %, `pres` −0.1 %) is the same
magnitude as the `scroll` reference drift. P1 works in the other scenes on the
same passes: `still` goes 143.8 → 587.1 fps with `bbytes` 32,768 → ~7,373 and
all frames banded, and `iso` goes 115.6 → 178.1 fps with `bbytes` 32,768 →
20,480 and all frames banded.

## Scaled probe env (`esp32s3_scaled`)

`[env:esp32s3_scaled]` extends `[env:esp32s3]` but sets `LOGICAL_WIDTH` and
`LOGICAL_HEIGHT` to 100, so the driver renders a 100×100 logical framebuffer and
scales it onto the unchanged 128×128 ST7735. Because 128/100 is not an integer,
this takes the fractional nearest-neighbour path (the `yLUT` branch, a 1.28×
factor) rather than the 1:1 or integer 2× fast paths the full-resolution envs
use. Its purpose is to exercise that fractional scaling together with a partial
present.

With P1 off, `bbytes` is the whole window: 128×128×2 = 32 768 B. With P1 on,
`bbytes` is only the banded rows the dirty grid maps onto physical rows, so it
drops below 32 768 in `still` and `iso` and stays at 32 768 in `scroll`. A band
is mapped through `yLUT` to whole physical rows, so the byte count is always a
multiple of 128×2 = 256 B; the band counts are the rows the map covered, not a
fraction. The CSV cannot show image correctness, so watch the panel for shear or
a missing physical row at a band edge - that is what the fractional map can get
wrong.

## Static-layer snapshot (P4) in `iso`

`[env:esp32s3_p4]` and `[env:esp32dev_p4]` build the same probe with
`-D PIXELROOT32_ENABLE_STATIC_LAYER_SNAPSHOT=1 -D PROBE_STATIC_SNAPSHOT=1`. With
the flag on, `iso` stops rebuilding its 225-cell room every frame:

- **Cold frame** (scene entry, or after any mode change): `restore()` reports
  cold, so the room is drawn as before, *then captured* into a full logical
  framebuffer, and only then is the ball drawn. Because the capture happens
  between the room and the ball, the ball is never part of the snapshot.
- **Warm frames**: `restore()` repaints the room from the snapshot - with dirty
  regions on, only the cells last frame's ball dirtied - and the ball is drawn
  on top. The room's draw cost (`dwork`) collapses to a memcpy of the touched
  cells.

The probe does not forward the snapshot advice to `beginFrame()`, so the clear
still runs on every `iso` frame; selecting only the cells the ball dirtied is
what keeps the restore cheap. The snapshot is invalidated on every mode change,
so each `iso` entry starts from a fresh cold capture.

The `static_rebuild` scene does forward its cache advice with the same camera
sample `draw()` uses, so `beginFrame()` can skip the clear on a frame the cache
would restore by memcpy. Because the camera moves every frame, the cache needs a
rebuild there and the advice reports no suppression.

What this should look like on the panel: the room is **identical** to the
non-P4 `iso` (same diamond, same cells), the **ball keeps moving**, and there is
**no trail** - a trail would mean the restore is not repainting the cells the
ball left. Read the `iso` rows with the flag on and off for the same board: P4
can only remove up to `dwork` (minus the restore copy), and `bbytes`/`pres` only
change if the removed CPU work was what held the frame rate back.

The two CPU-throttled envs (`esp32dev_80`, `esp32dev_p4_80`) pin the core to
80 MHz via `-D PROBE_CPU_MHZ=80`, to expose the CPU-bound side of the same
scene - the slower the CPU, the larger the `dwork` P4 has to remove.

| Env | Board | Panel | CPU | P4 |
|-----|-------|-------|-----|----|
| `esp32s3` | ESP32-S3 | ST7735 128×128 | 240 MHz | off |
| `esp32s3_p4` | ESP32-S3 | ST7735 128×128 | 240 MHz | **on** |
| `esp32dev_80` | ESP32 | ILI9341 320×240 | 80 MHz | off |
| `esp32dev_p4_80` | ESP32 | ILI9341 320×240 | 80 MHz | **on** |
| `esp32dev` | ESP32 | ILI9341 320×240 | 240 MHz | off |
| `esp32dev_p4` | ESP32 | ILI9341 320×240 | 240 MHz | **on** |

## How the telemetry is wired

The probe reads `pixelroot32::core::telemetry` (`include/core/RenderTelemetry.h`),
enabled by `-D PIXELROOT32_ENABLE_RENDER_TELEMETRY=1`:

| Field group | Filled by |
|-------------|-----------|
| `updateUs`, `eventsUs`, `drawUs`, `presentUs` | `Engine::run()`, reusing the profiler's four `micros()` marks |
| `clearUs`, dirty counts | `Renderer::beginFrame()` |
| `presentedBanded` | `Renderer::presentPartial()`, when it sends row bands |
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
[INFO] # dirty_regions=1 lines_per_block=60 twelve_bit=1 partial_present=1
[INFO] # spi_hz=55000000
[INFO] # scene_seconds=15 warmup_ms=2000
[INFO] # one row per second; filter with: grep 'scene='
[INFO] # static_cache alloc=1 bytes=76800 free_heap=250264 max_alloc=110580
[INFO] # engine.init ok free_heap=137476 max_alloc=69620
[INFO] # scene ready
[INFO] # running
[INFO] # scene=scroll start t=17040ms
[PROFILING] scene=scroll frames=41 fps=41.0 upd=6 evt=1 draw=9104 clr=3102 dwork=6002 pres=23110 btot=23044 ... dirty=0.998 dm=1200 dc=1200 band=0 full=41 sfr=494
[INFO] # scene=scroll done banded=0 full=383
```

The engine's own profiler lines (`[Engine] FPS: ...`, `[Engine] Heartbeat...`)
are interleaved on the same port; `grep 'scene='` keeps only the CSV.
