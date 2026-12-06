# Architecture Index - PixelRoot32 Game Engine

> **NOTE:** This is the main entry point for architecture documentation. For detailed narratives and design philosophy, see the files in this folder. For ESP32 rendering pipeline details, see the ESP32 section below.

---

## Quick Navigation

### Layer Architecture

| Layer | Document | Description |
|-------|----------|-------------|
| **Layer 0** | [Hardware Layer](./layer-hardware.md) | ESP32, displays, audio hardware, PC simulation |
| **Layer 1** | [Driver Layer](./layer-drivers.md) | TFT_eSPI, U8G2, SDL2, AudioBackends |
| **Layer 2** | [Abstraction Layer](./layer-abstraction.md) | DrawSurface, PlatformMemory, Logging, Math |
| **Layer 3** | [System Layer](./layer-systems.md) | Renderer, Audio, Physics, UI subsystems |
| **Layer 4** | [Scene Layer](./layer-scene.md) | Engine, SceneManager, Entity, Actor hierarchy |

### Subsystem Deep Dives

| Subsystem | Document | Description |
|-----------|----------|-------------|
| **Audio NES** | [Audio Subsystem](./audio-subsystem.md) | 4-channel NES-style: shared `ApuCore`, `AudioScheduler`, backends |
| **Physics** | [Physics Subsystem](./physics-subsystem.md) | Flat Solver, collisions, CCD |
| **Memory** | [Memory System](./memory-system.md) | Smart pointers, RAII, ESP32 DRAM |
| **Resolution Scaling** | [Resolution Scaling](./resolution-scaling.md) | Logical vs physical resolution |
| **Tile Animation** | [Tile Animation](./tile-animation.md) | Lookup tables, O(1) resolve |
| **Projected Tilemap Producer Obligations** | [Projected Tilemap: Producer Obligations](./projected-tilemap-producer-obligations.md) | What a `TileMapGeneric<T>` must emit for `drawTileMap`'s projected path (engine-facing, not an editor contract) |
| **Touch Input** | [Touch Input](./touch-input.md) | Pipeline, XPT2046, calibration |
| **Networking** | [Networking Subsystem](./networking-subsystem.md) | ESP-NOW, loopback, reliability, convergent counter |
| **Persistence** | [Persistence Subsystem](./persistence-subsystem.md) | Key-value and slot stores, record envelope, NVS, host files, flash-write stall |
| **Extensibility** | [Extending PixelRoot32](../guide/extending-pixelroot32.md) | Custom drivers, configuration |

### API Reference

| Module | Document |
|--------|----------|
| Configuration | [config.md](../api/config.md) |
| Math | [math.md](../api/math.md) |
| Core | [core.md](../api/core.md) |
| Physics | [physics.md](../api/physics.md) |
| Graphics | [graphics.md](../api/graphics.md) |
| UI | [ui.md](../api/ui.md) |
| Audio | [audio.md](../api/audio.md) |
| Input | [input.md](../api/input.md) |
| Persistence | [persistence.md](../api/persistence.md) |
| Platform | [platform.md](../api/platform.md) |

---

## Core Class Hierarchy

```mermaid
graph TD
  Entity --> Actor
  Actor --> PhysicsActor
  PhysicsActor --> StaticActor
  PhysicsActor --> KinematicActor
  PhysicsActor --> RigidActor
  StaticActor --> SensorActor
  Entity --> UIElement
  UIElement --> UILayout
  UILayout --> UIAnchorLayout
  UILayout --> UIGridLayout
  UILayout --> UIHorizontalLayout
  UILayout --> UIVerticalLayout
  UIElement --> UIButton
  UIElement --> UILabel
  UIElement --> UICheckBox
  UIElement --> UIPanel
  UIElement --> UIPaddingContainer
  UIElement --> UITouchElement
  UITouchElement --> UITouchButton
  UITouchElement --> UITouchCheckbox
  UITouchElement --> UITouchSlider
  Entity --> ParticleEmitter
  DrawSurface --> BaseDrawSurface
```

---

## Subsystem Modular Compilation

| Subsystem | Enable Flag | Default |
|-----------|-------------|---------|
| Audio | `PIXELROOT32_ENABLE_AUDIO` | Enabled |
| Physics | `PIXELROOT32_ENABLE_PHYSICS` | Enabled |
| UI System | `PIXELROOT32_ENABLE_UI_SYSTEM` | Enabled |
| Particles | `PIXELROOT32_ENABLE_PARTICLES` | Enabled |
| Touch Input | `PIXELROOT32_ENABLE_TOUCH` | Disabled |
| Networking (ESP-NOW) | `PIXELROOT32_ENABLE_NETWORKING` | Disabled |
| Persistence (save data) | `PIXELROOT32_ENABLE_PERSISTENCE` | Disabled |
| Tile Animations | `PIXELROOT32_ENABLE_TILE_ANIMATIONS` | Disabled |
| Static tilemap FB snapshot (4bpp) | `PIXELROOT32_ENABLE_STATIC_TILEMAP_FB_CACHE` | Enabled (`PlatformDefaults.h`) |
| Partial present (row bands) | `PIXELROOT32_ENABLE_PARTIAL_PRESENT` | Disabled |
| Render telemetry | `PIXELROOT32_ENABLE_RENDER_TELEMETRY` | Disabled |
| Debug Overlay | `PIXELROOT32_ENABLE_DEBUG_OVERLAY` | Disabled |

---

## ESP32 Rendering Pipeline and Tilemap Caching

On ESP32 with **TFT_eSPI** (`TFT_eSPI_Drawer`), the logical framebuffer is typically an **8-bit color-depth sprite** (`TFT_eSprite`). Each frame:

1. **`Renderer::beginFrame()`** obtains a pointer to that buffer via **`DrawSurface::getSpriteBuffer()`** (when the driver supports it), clears the buffer, then draws the scene.
2. **1bpp / 2bpp / 4bpp tilemaps and sprites** write **directly into that buffer** (matching TFT_eSPI's 8bpp packing for RGB565), avoiding a virtual `drawPixel` per pixel. The 1bpp path — all text, `MultiSprite` layers and 1bpp tilemaps — joined the direct path in `d6dc9ae`; the virtual route remains as the fallback for surfaces without an 8bpp buffer (U8G2, SDL2).
3. **`present()` / `sendBuffer()`** converts logical 8bpp rows to **RGB565** — or to packed **RGB444** when `PIXELROOT32_TFT_12BIT_COLOR=1` — using a LUT and pushes pixels to the panel via **DMA**. The last block of the frame is left in flight and flushed at the start of the next `sendBuffer()`, so its SPI time overlaps the next frame's work; see the **shared SPI bus contract** in [Driver Layer](./layer-drivers.md#tft_espi-driver).
4. **`Renderer::presentPartial()`** — with `PIXELROOT32_ENABLE_PARTIAL_PRESENT=1` and the dirty grid on — replaces the full-frame push with up to 8 row bands (`graphics/PresentBands.h`, `kMaxBands`) built from the union of the current and previous frame's marks, and `TFT_eSPI_Drawer::presentBands()` opens one `setAddrWindow` per band through the same block, DMA and profiling pipeline. It falls back to a full frame at `0.75` coverage (`kFullFrameThreshold`), on a fully dirty grid, or when nothing was marked, and is refused on any frame that drew a `LayerType::Static` tilemap layer. `TFT_eSPI_Drawer::sendBufferScaled()` is a one-line wrapper around `presentBands()` with a single full-frame span, so full and partial present share one pipeline and the deferred-DMA flush lives in `presentBands()`.

### Static Tilemap Layer Cache

The engine provides **`pixelroot32::graphics::StaticTilemapLayerCache`** (`include/graphics/StaticTilemapLayerCache.h`): a **4bpp tilemap** helper that can snapshot the logical framebuffer after drawing a **static** group of `TileMap4bppDrawSpec` entries, then on subsequent frames **`memcpy`** that snapshot back and redraw only the **dynamic** group.

- **Allocation:** `allocateForLogicalSize` / `allocateForRenderer` in `Scene::init()`
- **Opt-out:** build flag `PIXELROOT32_ENABLE_STATIC_TILEMAP_FB_CACHE=0`, or `setFramebufferCacheEnabled(false)`
- **Example:** `examples/animated_tilemap` — `AnimatedTilemapScene`

**Game / scene developer contract:**

- Call **`invalidate()`** when something inside the **static** group changes visually
- **Dynamic** layers are drawn every frame on the fast path—no invalidation needed
- **Scroll:** cache rebuilds when the camera sample changes; no extra invalidation solely for scroll


### Static Layer Snapshot

The engine also provides **`pixelroot32::graphics::StaticLayerSnapshot`** (`include/graphics/StaticLayerSnapshot.h`) for static layers the cache above cannot reach. `StaticTilemapLayerCache` **owns** the tilemaps it caches and redraws them when the cache goes cold, which presupposes a `TileMap4bpp` exists. An isometric or oblique floor has none in the default build — `drawTileMap` assumes axis-aligned cells and cannot express a diamond unless given a projection (`PIXELROOT32_ENABLE_TILEMAP_PROJECTION`, default `0`) — so game code draws it sprite-per-cell.

`StaticLayerSnapshot` inverts that relationship and **never draws anything**: the game calls **`capture()`** when the framebuffer holds its static layers and **`restore()`** on later frames. What those layers are, and how they were drawn, is not the cache's concern — which is precisely what makes it projection-agnostic.

- **Allocation:** `allocateForLogicalSize` / `allocateForRenderer` in `Scene::init()`
- **Opt-in:** build flag `PIXELROOT32_ENABLE_STATIC_LAYER_SNAPSHOT=1` (default `0`)
- **Cost:** one logical framebuffer of heap per allocating scene (~57 KB at 240×240)
- **Example:** [`graphics/iso_dungeon`](https://github.com/PixelRoot32-Game-Engine/PixelRoot32-Demo-Projects/tree/main/graphics/iso_dungeon) — `RoomRenderer` (PixelRoot32-Demo-Projects)

**Game / scene developer contract:**

- Call **`capture()`** after the static layers and **before** anything dynamic — whatever is on the framebuffer at that instant is what every later `restore()` reproduces
- Call **`invalidate()`** when the static layers would draw differently; the snapshot cannot detect this and deliberately does not try
- Entities that must be depth-sorted against a mover stay **outside** the snapshot, in the per-frame sort
- **Dirty Regions Interaction:** with dirty regions enabled `restore()` repaints only the previously-dirtied cells; without them it copies the whole buffer. When `beginFrame()` wipes the entire framebuffer — a fully-dirty grid, or nothing moved last frame — a per-cell restore would be unsound, so `Renderer` records what its clear did and the snapshot falls back to a full copy.

---

## Related Documentation

| Document | Description |
|----------|-------------|
| [API Reference](../api/index.md) | Complete API documentation index |
| [Getting Started](../guide/getting-started.md) | First steps with the engine |
| [Style Guide](../guide/coding-style.md) | Coding conventions |
| [Platform Compatibility](../guide/platform-compatibility.md) | Supported hardware matrix |
| [Testing](../guide/testing.md) | Unit and integration testing |
| [MusicPlayer Guide](../guide/music-player-guide.md) | Background music, multi-track, tempo/BPM |

---

## Detailed Architecture

For comprehensive narrative documentation including:

- Executive summary and design philosophy
- Design philosophy and modularity explanation
- Layer hierarchy in depth
- Module dependencies diagram
- Performance optimizations detail
- Configuration and compilation flags

**See:** [Layer Abstraction](./layer-abstraction.md) - Design philosophy and layer details