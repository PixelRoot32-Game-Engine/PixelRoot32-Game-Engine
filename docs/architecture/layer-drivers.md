# Layer 1: Driver Layer

## Responsibility

Platform-specific hardware abstraction that bridges the gap between hardware and the engine's abstract interfaces.

**Design Pattern**: Concrete implementation of abstractions defined in Layer 2.

---

## ESP32 Drivers

| Driver | File | Description |
|--------|------|-------------|
| `TFT_eSPI_Drawer` | `drivers/esp32/TFT_eSPI_Drawer.cpp` | TFT display driver (ST7789, ST7735, ILI9341) |
| `U8G2_Drawer` | `drivers/esp32/U8G2_Drawer.cpp` | Monochrome OLED driver (SSD1306, SH1106) |
| `ESP32_I2S_AudioBackend` | `drivers/esp32/ESP32_I2S_AudioBackend.cpp` | I2S audio backend for external DACs |
| `ESP32_DAC_AudioBackend` | `drivers/esp32/ESP32_DAC_AudioBackend.cpp` | Internal DAC audio backend |
| `ESP32AudioScheduler` | `audio/ESP32AudioScheduler.cpp` | Multi-core audio scheduler (FreeRTOS task) |
| `Esp32NvsKeyValueStore`, `Esp32NvsSlotStore` | `drivers/esp32/Esp32NvsStore.cpp` | Persistence over ESP-IDF NVS (`PIXELROOT32_ENABLE_PERSISTENCE`); see [Persistence Subsystem](./persistence-subsystem.md) |

### TFT_eSPI Driver

The primary color display driver using the popular TFT_eSPI library.

**Features**:
- Hardware SPI communication
- DMA support for fast transfers
- Resolution scaling (nearest-neighbor)
- Double-buffering for smooth rendering
- Deferred DMA wait: the last block of a frame stays in flight and is flushed at the start of the next `sendBuffer()`, so the tail of the SPI transfer overlaps the next frame's update and draw
- Optional 12-bit RGB444 wire format (`PIXELROOT32_TFT_12BIT_COLOR`, off by default, experimental)

**Shared SPI bus contract**: because the last DMA block of a frame is still in flight when `sendBuffer()` returns, **any code that touches the SPI bus, the TFT, or frees/reallocates the DMA line buffers must call `TFT_eSPI_Drawer::waitForPendingDMA()` first**. Otherwise it either corrupts the still-open SPI transaction or reads a buffer DMA is streaming from. The engine already guards the touch bridge, `freeScalingBuffers()`, the destructor, `init()` and `setRotation()`; a **new** peripheral on the shared bus (SD card, second display, raw SPI sensor) has to add the same call. It is a no-op when nothing is pending. See [ESP32 Performance Guide](../guide/performance/esp32-performance.md#shared-spi-bus-contract).

**Skipped frames close the transaction too**: the deferral assumes a following `present()` will settle the in-flight block, which only holds while every frame is drawn. A scene reporting `shouldRedrawFramebuffer() == false` makes `Engine` skip `draw()` and `present()` entirely, so it calls `DrawSurface::flushPendingTransfers()` instead — a base-class no-op that `TFT_eSPI_Drawer` overrides with `waitForPendingDMA()`. Without it the bus would stay claimed for as long as the scene held still. Note this cannot be folded into `processEvents()`: `Engine` runs that *before* `draw()`, so flushing there would wait out the DMA ahead of the very work it is meant to overlap.

**Partial present (implemented, off by default):** with `PIXELROOT32_ENABLE_PARTIAL_PRESENT=1` and the dirty grid on, `Renderer::presentPartial()` turns the frame's marks into up to 8 row bands (`graphics/PresentBands.h`, `kMaxBands`) and `TFT_eSPI_Drawer::presentBands()` opens one `setAddrWindow` per band, pushing each through the same block pipeline, DMA deferral and profiling as a full frame. No frame-to-frame diff buffer is needed: the engine already knows what it drew, and each band carries the union of the current frame's marks and the previous frame's, because `beginFrame` has already blanked the latter in the framebuffer. The flag requires `PIXELROOT32_ENABLE_DIRTY_REGIONS=1` (without it the feature is a silent no-op), costs no extra RAM, and needs a row-addressable driver: the `DrawSurface::presentBands()` default ignores the spans and presents the full frame. The probe counts banded and full frames separately (`band=`, `full=` columns and the `# scene=<name> done banded=<n> full=<n>` line) and ships twin `_pp_off` envs for the off/on passes.

It falls back to a full-frame present when the bands cover `0.75` (`kFullFrameThreshold`) or more of the frame height, when the grid is fully dirty, or when nothing was marked. It is also refused on any frame that drew a `LayerType::Static` tilemap layer: such a layer paints its cells without marking the grid, so its changed rows would be in neither frame's marks. A rebuilt `StaticTilemapLayerCache` repaint is refused for the same reason, while the cache's unchanged-snapshot `memcpy` is safe and still bands.

Measured at 240 MHz on the classic board with `tools/render_baseline_probe` (P1 off -> on): `still` 35.5 -> 64.2 fps (115 200 -> 53 760 B, dirty 0.21), `scroll` 29.9 -> 31.2 (115 200 B unchanged, dirty 1.0), `iso` 31.1 -> 42.1 (65 280 B, dirty 0.25). On the ESP32-S3 at 128×128 RGB565: `still` 144.7 -> 565.5 fps (32 768 -> 7 405 B) and `iso` 116.3 -> 178.0 (20 480 B). At full coverage it is inert — the null test measured a median FPS delta of 0.000% and a present-time delta of -0.196% — so it costs nothing when it cannot help. See [ESP32 rendering](./architecture-index.md#esp32-rendering-pipeline-and-tilemap-caching) for the pipeline and the caches it interacts with.

**Supported Displays**:
- ST7789 (240x240, 320x240)
- ST7735 (128x128, 160x128)
- ILI9341 (320x240)

### Framebuffer snapshot pipeline (driver contract)

The three caches — `StaticTilemapLayerCache`, `StaticLayerSnapshot` and `ScrollingLayerSnapshot` — do their work on the **8bpp logical framebuffer**, not on the panel. They obtain it with `DrawSurface::getSpriteBuffer()`, so a driver that returns `nullptr` there simply makes them unavailable: every entry point reports cold and the scene draws normally.

| Driver | `getSpriteBuffer()` | Consequence |
|---|---|---|
| `TFT_eSPI_Drawer` | non-null (`TFT_eSprite`) | The caches work; the ESP32 path this exists for |
| `U8G2_Drawer` | null | 1bpp output, no snapshot |
| `SDL2_Drawer` | null | Native builds get no snapshot outside tests; the host suites supply one through `test/mocks/MockDrawSurface.h` |

`ScrollingLayerSnapshot` adds three driver-facing requirements on top of that:

- **Display offset is moved and restored.** `capture()` and `recenter()` walk the world in view-sized panels: each panel sets `Renderer::setDisplayOffset()` to that panel's world origin, draws the static layers, and copies the panel out of the framebuffer. The caller's incoming offset is restored before returning, and the caller's next draw must never observe a panel offset. `getXOffset()` / `getYOffset()` are what a scene converts back to a camera anchor (`camX = -renderer.getXOffset()`).
- **Each panel starts from a cleared framebuffer.** The class memsets the logical frame before every panel, so a background that does not cover the whole view lands in the buffer the way a fresh frame would show it. The panel draw is the scene's own callback, so with a per-panel clear nothing of the previous panel leaks into the next.
- **Bytes written outside the draw paths must be declared.** Row copies and `memmove` write the framebuffer without going through a draw primitive, so nothing marks those cells. `ScrollingLayerSnapshot` calls `Renderer::markScrollingSnapshotRect()` (declared only while `PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT=1`) after `restore()`, `capture()` and `recenter()`; without it a dirty-region present would send only the cells the movers touched and leave the panel on the previous frame.

The clear of `beginFrame()` is suppressed only through the same public advice path the other caches use (`Renderer::accumulateFramebufferClearSuppressionAdvice`), and only on frames a `restore()` will cover. On a cold capture the clear still happens, because the panels need it. See [ESP32 Rendering Pipeline and Tilemap Caching](./architecture-index.md#esp32-rendering-pipeline-and-tilemap-caching) for the cache contracts and [Graphics API](../api/graphics.md#scroll-aware-static-layer-snapshot-scrollinglayersnapshot) for the snapshot API.

### U8G2 Driver

Driver for monochrome OLED displays using the U8G2 library.

**Features**:
- I2C and SPI support
- 1MHz I2C bus overclocking for 60 FPS
- Page buffer mode for memory efficiency

**Supported Displays**:
- SSD1306 (128x64, 128x32)
- SH1106 (128x64)

### Audio Drivers

#### ESP32_I2S_AudioBackend

For high-quality audio with external DACs (MAX98357A, PCM5102).

```cpp
ESP32_I2S_AudioBackend audioBackend(26, 25, 22, 22050);
// BCLK=26, LRCK=25, DOUT=22, 22050Hz sample rate
```

**Features**:
- I2S peripheral with DMA
- Standard sample rates (11025, 22050, 44100 Hz)
- Pinned to Core 0 (separate from game loop)

#### ESP32_DAC_AudioBackend

For retro-style audio using the internal 8-bit DAC.

```cpp
ESP32_DAC_AudioBackend audioBackend(25, 11025);
// GPIO 25, 11025Hz for retro feel
```

**Features**:
- 8-bit resolution
- Software-based sample pushing
- 0.7x attenuation to prevent saturation

---

## Native (PC) Drivers

| Driver | File | Description |
|--------|------|-------------|
| `SDL2_Drawer` | `drivers/native/SDL2_Drawer.cpp` | SDL2 graphics simulation |
| `SDL2_AudioBackend` | `drivers/native/SDL2_AudioBackend.cpp` | SDL2 audio backend |
| `NativeAudioScheduler` | `audio/NativeAudioScheduler.cpp` | Native thread-based scheduler |
| `HostFileKeyValueStore`, `HostFileSlotStore` | `drivers/native/HostFileStore.cpp` | Persistence as one file per key or slot (`PIXELROOT32_ENABLE_PERSISTENCE`); see [Persistence Subsystem](./persistence-subsystem.md) |
| `MockArduino` | `platforms/mock/MockArduino.cpp` | Arduino API emulation |

### SDL2_Drawer

Graphics driver for PC development using SDL2.

**Features**:
- Windowed and fullscreen modes
- Hardware acceleration via SDL2
- Mouse-to-touch event conversion (when touch enabled)
- Pixel-perfect scaling options

### SDL2_AudioBackend

Audio driver using SDL2's audio subsystem.

**Features**:
- Standard audio device access
- Callback-based sample generation
- Thread-safe command queue

### SDL subsystem ownership (native)

Each native driver owns exactly the SDL subsystem it initialised, and nothing
else:

- `SDL2_Drawer::init()` acquires `SDL_INIT_VIDEO` and its destructor releases
  that flag; `SDL2_AudioBackend::init()` acquires `SDL_INIT_AUDIO` and its
  destructor closes its device and releases that flag.
- Neither driver calls `SDL_Quit()`. Tearing the whole library down from a
  destructor made the teardown depend on the destruction order of the
  application's namespace-scope objects: the documented `platforms/native.h`
  pattern declares the audio backend **before** the `Engine`, so the drawer died
  first and freed the audio state the backend still held (issue #273,
  `0xC0000005` on roughly 40% of window closes on Windows). The process exit
  reclaims the library instead.
- The audio backend's destructor skips the `SDL_CloseAudioDevice()` when
  `SDL_WasInit(SDL_INIT_AUDIO)` is already false, so an earlier teardown is
  survivable rather than fatal.
- Because the engine never calls `SDL_Quit()`, a native application may
  initialise other SDL subsystems (game controller, joystick) for its own use
  and keep them; the engine will not take them down.

**Known limit:** the device is closed by the backend, and the backend is owned by
the application, not by the engine. Closing it before the `AudioEngine` dies
therefore requires the application to destroy the backend first, which the
documented declaration order does not do. Under that order the SDL audio
callback can still run between `~Engine` and `~SDL2_AudioBackend` -- a
microsecond window against a callback every ~46 ms at 1024 samples / 22 050 Hz.
The reported shutdown crash is fixed; unifying the device's lifetime under one
owner that closes it before the audio engine dies is the remaining step.
Pinned by `test/test_native_sdl_teardown/` in `native_test_sdl_teardown`.

### NativeAudioScheduler

Thread-based audio scheduling for PC platforms.

**Features**:
- Dedicated high-priority thread
- Sample-accurate timing
- Lock-free command queue

---

## Driver Selection

Drivers are selected at compile-time via build flags:

```ini
# platformio.ini

# Use TFT_eSPI (default)
build_flags = -D PIXELROOT32_USE_TFT_ESPI_DRIVER

# Use U8G2 for OLED
build_flags = -D PIXELROOT32_USE_U8G2

# Custom display
custom_display = new MyCustomDriver()
```

---

## Creating Custom Drivers

See [Extending PixelRoot32](../guide/extending-pixelroot32.md) for detailed instructions on creating custom display and audio drivers.

Quick overview:

```cpp
#include <graphics/BaseDrawSurface.h>

class MyCustomDriver : public pixelroot32::graphics::BaseDrawSurface {
public:
    void init() override;
    void drawPixel(int x, int y, uint16_t color) override;
    void clearBuffer() override;
    void sendBuffer() override;
};
```

---

## Related Documentation

- [Abstraction Layer](layer-abstraction.md) - Interfaces these drivers implement
- [Hardware Layer](layer-hardware.md) - Physical hardware details
- [System Layer](layer-systems.md) - High-level systems that use these drivers
- [Extending PixelRoot32](../guide/extending-pixelroot32.md) - How to create custom drivers
