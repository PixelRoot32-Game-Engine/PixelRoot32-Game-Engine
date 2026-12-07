# Camera Demo Example

> **⚠️ Demonstration example** — This project is provided **as an example** to showcase the capabilities of the PixelRoot32 Game Engine and what you can build with it. It may **not be 100% functional or finished**; some features can be incomplete, experimental, or work in progress.

One scene, one subject: **`Camera2D`** in a world wider than the screen.

The platformer around it — a cube, a ground strip, three platforms — exists only
to give the camera something to follow. What the example actually teaches is how
the three camera APIs coexist:

- **`Camera2D`** — `followTarget()` with smoothing, horizontal bounds, locked vertical scroll.
- **`CameraEffects`** — shake, punch and offset, as a per-frame *offset*.
- **`CameraTween`** — a scripted pan, as a *position*.

That last distinction is the point of the example. See
[Effects and tweens](#effects-and-tweens).

Parallax is here for the same reason the platformer is: three layers scrolling at
their own rates are the cheapest way to see that the camera is moving at all.

> **Looking for scene transitions?** They used to live in a second scene in this
> example, which made it a transitions demo wearing a camera demo's clothes.
> Transitions are demonstrated in
> [PixelRoot32-Demo-Projects](https://github.com/PixelRoot32-Game-Engine/PixelRoot32-Demo-Projects),
> where complete projects belong.

## Requirements (build flags)

- **`PIXELROOT32_ENABLE_SCENE_ARENA`**
- **`PIXELROOT32_ENABLE_CAMERA_EFFECTS=1`** — shake / punch / offset
- **`PIXELROOT32_ENABLE_CAMERA_TWEEN=1`** — the scripted camera pan
- **`PIXELROOT32_ENABLE_PHYSICS=1`** — the follow target needs to move and land

`lib/platformio.ini` also turns **off** what the subject does not need: audio,
particles, the UI system, and — since there is only one scene —
`PIXELROOT32_ENABLE_SCENE_TRANSITIONS`, which otherwise defaults to `1`. Measured
on `esp32dev`, switching that last one off saves **1,552 bytes of flash and 40
bytes of RAM**. The flag list is part of the lesson: it tells you what each
feature costs.

Everything else follows the defaults in
[`PlatformDefaults.h`](../../include/platforms/PlatformDefaults.h). See
**`platformio.ini`** in this folder for the `native`, `esp32dev` and P1 harness
presets.

The scene expects **`extern pixelroot32::core::Engine engine`** (see
`src/platforms/native.h`, `esp32_dev.h`, `esp32_classic.h`, `esp32_s3.h`, and
`main.cpp`).

## Platforms

| Environment | Notes |
|-------------|--------|
| **`native`** | SDL2 window, 240×240 logical size. |
| **`esp32dev`** | **ST7789** TFT 240×240, TFT_eSPI-style pin defines in `platformio.ini`. |
| **`esp32dev_ili9341`** | Classic ESP32 + **ILI9341** 240×320 rotated to a **320×240** window, 12-bit wire format. P1 **off** (base arm). |
| **`esp32dev_ili9341_p1`** | Same board and flags, **`PIXELROOT32_ENABLE_PARTIAL_PRESENT=1`** (P1 on). |
| **`esp32s3_st7735`** | ESP32-S3 + **ST7735** 128×128 on HSPI, RGB565, core 2.0.14. P1 **off** (base arm). |
| **`esp32s3_st7735_p1`** | Same board and flags, **`PIXELROOT32_ENABLE_PARTIAL_PRESENT=1`** (P1 on). |

The engine version or Git branch is set in **`lib_deps`** in `platformio.ini`.

## P1 acceptance harness

The four `_ili9341` / `_st7735` environments are the real-scene measurement rig
for partial present (P1). They build this demo unchanged — real camera follow,
physics, parallax, and no `shouldRedrawFramebuffer()` skip — for the two test
boards, each as an **off/on pair** around
`PIXELROOT32_ENABLE_PARTIAL_PRESENT`. The base env and its `_p1` twin differ by
that one flag, so the A/B is the pair and nothing else.

Every measurement env also enables the signals the comparison reads:

- `PIXELROOT32_ENABLE_DIRTY_REGIONS=1` — the dirty grid P1 presents through.
- `PIXELROOT32_DEBUG_MODE` + `PIXELROOT32_ENABLE_PROFILING` — the engine's
  once-per-second `FPS: ... | Draw | Present` line and the driver's
  `[TFT sendBufferScaled avg]` line.
- `CAMERA_AUTOPAN=1` — the `# autopan phase=` markers described below.

`PIXELROOT32_ENABLE_RENDER_TELEMETRY` and
`PIXELROOT32_ENABLE_DIRTY_REGION_PROFILING` are deliberately **off**: this demo
installs no telemetry sink, and the dirty profiling would log `dirty_ratio` on
every frame, flooding the capture and perturbing the loop. `dirty_ratio` is not
a per-frame signal in this harness; compare P1 against the base arm with the
once-per-second rows, bucketed by the phase markers.

Audio, particles and the UI stay off, and the camera capabilities stay on:
the frame has to be the real game frame or the measurement is not the P1
question. `LOGICAL_WIDTH=320` / `LOGICAL_HEIGHT=240` on the classic envs size the
scene's camera and tilemap to the post-rotation window that `DisplayConfig`
produces; the S3 panel is not rotated, so 128×128 is both physical and logical.

### Auto-drive (no buttons)

The four harness envs define `CAMERA_AUTOPAN=1`: the scene replaces the pad's
movement and jump with a fixed **6 s cycle** driven by `millis()`, so a capture
taken with nobody at the board still exercises both dirty regimes:

| Time | Input | Regime |
|------|-------|--------|
| 0–2 s | move right | scrolling, high `dirty_ratio` |
| 2–3 s | idle | static frame, low `dirty_ratio` |
| 3–5 s | move left | scrolling, high `dirty_ratio` |
| 5–6 s | idle | static frame, low `dirty_ratio` |

Jump stays disabled. Each phase entry emits exactly one
`# autopan phase=<name>` line (`scroll_right`, `idle_after_right`,
`scroll_left`, `idle_after_left`), including the initial phase on boot, so the
once-per-second FPS and driver rows
can be bucketed by regime. The cycle is identical in both arms, so the off/on
pair still differs only in `PIXELROOT32_ENABLE_PARTIAL_PRESENT`. Without the
macro (`native`, `esp32dev`, any normal game) the input path is untouched.

### Board wiring

The pin blocks are copied from `tools/render_baseline_probe/platformio.ini`,
the configuration that runs on these boards.

| Signal | Classic ESP32 + ILI9341 | ESP32-S3 + ST7735 |
|--------|-------------------------|-------------------|
| Panel | ILI9341 240×320, rotation 3, **12-bit**, 55 MHz | ST7735 128×128, HSPI, RGB565, 40 MHz |
| MOSI | 23 | 12 |
| MISO | 22 | 9 |
| SCLK | **14** | 13 |
| DC | 2 | 10 |
| RST | 4 | 11 |
| CS | 15 | 9 |
| BL | 16 | 38 |
| Buttons (Up/Down/Left/Right/A/B) | 32 / 33 / 25 / 26 / 27 / 13 | 4 / 5 / 6 / 7 / 15 / 16 |

> **Never map a button to GPIO 14 on the classic board.** It is the panel's
> `TFT_SCLK`, and `pinMode(14, INPUT_PULLUP)` after the display took the pin stops
> the SPI clock: the board hangs on the first `present()` with no panic and no
> reset. That is why the classic envs use `esp32_classic.h` instead of the
> `esp32dev` map, whose right button is 14.

### Building the S3 envs on Windows

With the framework pinned to 2.0.14, the S3 build hits Windows'
`CreateProcess` 32 767-character command-line limit: the translation unit fails
with `xtensa-esp32s3-elf-g++: error: CreateProcess: No such file or directory`.
The pin cannot be dropped (2.0.17 is the core that freezes DMA on the S3), and
the fix does not touch any versioned file — shorten the package paths with a
junction and point PlatformIO at it:

```powershell
cmd /c mklink /J C:\p "$env:USERPROFILE\.platformio"
$env:PLATFORMIO_PACKAGES_DIR = 'C:\p\packages'
pio run -e esp32s3_st7735
```

### On hardware (human step)

The builds are verified here; flashing, capture and the visual PASS are not.
With a board attached (the auto-drive cycle means a capture can run unattended):

1. Flash the base env, then its `_p1` twin, and capture the serial log while a
   host reads the port. With `PIXELROOT32_DEBUG_MODE` the logger writes to
   `Serial`; if nothing reads the port the loop spends the frame waiting and the
   animation looks frozen. That is the logger, not P1.
2. On the S3, the upload's RTS reset may leave the chip mute with a blank panel
   (the flash itself is fine). Reset it explicitly before capturing:

   ```powershell
   esptool.py --chip esp32s3 --port COMx --before default_reset --after watchdog_reset flash_id
   ```

3. Compare the `_p1` log against the base log: FPS, `Draw`, `Present` and the
   driver's `sendBufferScaled` totals, bucketed by the `# autopan phase=`
   markers. `dirty_ratio` is not printed per frame in this harness.

## Controls

- **Left / Right** — move (buttons **2** and **3** in `InputManager` order).
- **Jump** — button **4** (edge-triggered after release so holding does not spam jump).
- **B** — button **5**, fires the next camera effect in the cycle: shake, punch up/down/left/right, offset, then back to shake. The active one is named in the top-left corner.
- **Up** — button **0**, pans the camera to the third platform, holds, and pans back.
- **Down** — button **1**, cancels every active effect.

The physical pin behind each `InputManager` index is the platform header's
`BTN_UP` … `BTN_B` (see the wiring table above for the P1 harness boards).

Landing after a fall fires a short downward punch on its own, which is the more
realistic way to use the capability: an effect keyed to a game event rather than
to a button.

## Effects and tweens

The two capabilities look similar and behave very differently, which is the
reason they share one example.

**An effect is an offset, not a position.** `cameraEffects` resolves to a single
`Vector2` per frame, read through `getCameraEffectOffset()` and added to the
display offset at draw time. The camera's own position is never touched, so
`followTarget()` keeps working underneath a shake with no coordination at all.
Note that the offset is added to every parallax layer here — shaking only the
foreground would visibly tear the background away from it. The HUD is drawn after
the offset is cleared, so it stays rock steady while the world shakes.

**A tween is a position.** `CameraTween::update()` calls `camera.setPosition()`
directly. That means it competes with `followTarget()` for the same value, and
calling both in the same frame makes the follow win every time and the tween
appear to do nothing. This example suspends following for the duration of the
pan (`TourStage != Idle`), which is the pattern to copy.

The return leg targets wherever the player is when the hold ends, not where the
camera started — the player is free to keep walking during the pan, and returning
to a stale position would snap the camera on the next follow frame.

## Features

- **`Camera2D`**: follow target with smoothing, horizontal bounds, locked vertical scroll
- **Parallax**: three layers at 0.4×, 0.7× and 1.0× of the camera position
- **`CameraEffects`**: shake, four-way punch, offset, and a landing punch driven by a game event
- **`CameraTween`**: a two-leg scripted pan with `EaseInOutQuad`, holding at the target
- **`KinematicActor`** player cube (`PlayerCube`), gravity and one-way platform collision masks
- **Scene arena** for stable entity storage (fixed-size array, no heap allocation)

## File Structure

```
src/
├── CameraDemoScene.h/.cpp     — the scene: camera, parallax, effects, tween
├── PlayerCube.h/.cpp          — KinematicActor with gravity/jump/movement
├── GameConstants.h            — tile size, player dimensions, physics, effect and tween presets
├── GameLayers.h               — collision layer bitmasks
└── platforms/
    ├── native.h               — SDL2 engine wiring
    ├── esp32_dev.h            — ESP32 + ST7789 240×240 engine wiring
    ├── esp32_classic.h        — classic ESP32 + ILI9341 P1 wiring (buttons off GPIO 14)
    └── esp32_s3.h             — ESP32-S3 + ST7735 P1 wiring
```

## Documentation links

- [Graphics — Camera2D](../../docs/api/graphics.md#camera2d)
- [Core — Scene / entities](../../docs/api/core.md)
- [Physics — kinematic & static actors](../../docs/api/physics.md)
- [Architecture](../../docs/architecture/architecture-index.md)

## Build

Run from **`examples/camera`**:

```bash
pio run -e native
pio run -e esp32dev

# P1 acceptance harness (off/on pairs)
pio run -e esp32dev_ili9341
pio run -e esp32dev_ili9341_p1
```

```powershell
# S3 on Windows: short package path first (see above)
$env:PLATFORMIO_PACKAGES_DIR = 'C:\p\packages'
pio run -e esp32s3_st7735
pio run -e esp32s3_st7735_p1
```

> **Windows note.** The `native` environment compiles with MSYS2's MinGW `g++`.
> If `pio run -e native` fails with a bare `*** [...] Error 1` and no compiler
> diagnostic, `g++` is not on `PATH`. Add it before building:
> `export PATH="/c/msys64/mingw64/bin:$PATH"`.

## Upload (ESP32)

```bash
pio run -e esp32dev --target upload
```
