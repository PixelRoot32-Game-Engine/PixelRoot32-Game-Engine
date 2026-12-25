# API Reference: Graphics Module

> **Source of truth:**
> - `include/graphics/Renderer.h`
> - `include/graphics/Camera2D.h`
> - `include/graphics/CameraEffects.h`
> - `include/graphics/Color.h`
> - `include/graphics/Font.h`, `include/graphics/FontManager.h`
> - `include/graphics/StaticTilemapLayerCache.h`
> - `include/graphics/StaticLayerSnapshot.h`
> - `include/graphics/ScrollingLayerSnapshot.h`
> - `include/graphics/DirtyGrid.h`
> - `include/graphics/TileAnimation.h`
> - `include/graphics/DrawSurface.h`, `include/graphics/BaseDrawSurface.h`
> - `include/graphics/TransitionEffect.h`
> - `include/graphics/particles/*.h`

## Overview

This document covers the rendering system, sprites, tilemaps, colors, fonts, and particle system in PixelRoot32. The `Renderer` provides a unified high-level API for drawing shapes, text, and images, abstracting the underlying hardware implementation (such as `DrawSurface`).

## Platform Optimizations (ESP32)

The engine includes several low-level optimizations for the ESP32 platform to maximize performance:

- **DMA Support**: Buffer transfers to the display are handled via DMA (`pushImageDMA`), allowing the CPU to process the next frame concurrently.
- **IRAM Execution**: Critical rendering functions (`drawPixel`, `drawSpriteInternal`, `resolveColor`, `drawTileMap`) run from internal RAM (`IRAM_ATTR`).
- **Palette Caching**: Tilemaps cache the resolved RGB565 LUT per tile.
- **Viewport Culling**: All tilemap rendering functions automatically skip tiles outside the screen boundaries.
- **Dirty Region Tracking**: Selective framebuffer clear via `DirtyGrid` (double-buffer prev/curr with 8×8 cells), reducing memset overhead.
- **Direct logical framebuffer**: The `TFT_eSPI` driver exposes an 8bpp sprite memory buffer, enabling `Renderer` to write packed 2bpp/4bpp pixels directly without virtual function overhead.

### Multi-layer 4bpp tilemap framebuffer snapshot (`StaticTilemapLayerCache`)

Avoids redrawing "static" **4bpp** tilemaps every frame. It caches the static group of tiles into an internal buffer and restores it via `memcpy` each frame, so only dynamic elements need redrawing until the camera moves.

> **Dirty Regions Interaction:** When both the static cache and Dirty Regions are enabled, the cache advises `beginFrame()` to skip its selective or full clear if a cache `memcpy` will entirely overwrite the framebuffer anyway.

### Projection-agnostic static layer snapshot (`StaticLayerSnapshot`)

Requires `PIXELROOT32_ENABLE_STATIC_LAYER_SNAPSHOT=1` (default `0`).

Solves the same problem as `StaticTilemapLayerCache` for layers it cannot reach. That cache **owns** the `TileMap4bpp` it caches and redraws it when the cache goes cold — which presupposes a tilemap exists. An isometric or oblique floor has none by default: `drawTileMap` assumes axis-aligned cells and cannot express a diamond unless given a projection (`PIXELROOT32_ENABLE_TILEMAP_PROJECTION`, default `0`), so in the default build such a floor is drawn sprite-per-cell by game code.

`StaticLayerSnapshot` inverts the relationship and never draws anything. The game calls `capture(renderer)` at the moment the framebuffer holds its static layers, and `restore(renderer)` on later frames; what those layers are is not its concern, which is what makes it indifferent to the projection.

Two restore speeds:

| Dirty regions | What `restore()` does | Cost |
|---|---|---|
| Enabled | Repaints only the cells the previous frame's movers dirtied | Proportional to what moved |
| Disabled | Copies the whole buffer | One framebuffer `memcpy` |

Allocate with `allocateForRenderer()` in `Scene::init()` — never in the game loop — and call `invalidate()` whenever the static layers would draw differently (palette swap, camera move, a door opening). The class cannot detect that itself and deliberately does not try.

Every entry point degrades to "unavailable" rather than failing: no buffer, a failed allocation, a driver with no 8bpp framebuffer, or a resolution change since allocation all make `restore()` report cold, and the caller simply draws its static layers as before.

> **Correctness note:** `beginFrame()` sometimes clears the *entire* framebuffer — when the dirty grid is fully dirty, or when nothing moved on the previous frame. A per-cell restore after that would leave the static layers black outside the dirtied cells, so `Renderer` records whether its clear was selective and the snapshot falls back to a full copy when it was not.

> **Scene-switch note:** a selective restore is only sound when the frame continues the previous frame. A scene switch breaks that — the previous frame's dirty marks belong to a different scene — so `Engine` tracks a scene generation and forces a full redraw on the first frame after `setCurrentScene()`/`pushScene()`/`popScene()`. That makes `beginFrame()` take its full-clear path, the warm snapshot restore copy the whole buffer, and `presentPartial()` send the whole frame. Steady-state frames leave the generation unchanged and keep banding, so a warm snapshot frame that only moves a dynamic actor still presents in bands. This is what lets a game use `PIXELROOT32_ENABLE_PARTIAL_PRESENT=1` and a `StaticLayerSnapshot` without redrawing its static layer manually on scene entry.

Reference consumer: [`graphics/iso_dungeon`](https://github.com/PixelRoot32-Game-Engine/PixelRoot32-Demo-Projects/tree/main/graphics/iso_dungeon) in PixelRoot32-Demo-Projects.

### Scroll-aware static layer snapshot (`ScrollingLayerSnapshot`)

Requires `PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT=1` (default `0`).

`StaticLayerSnapshot` caches exactly one framebuffer, so its contract is "invalidate when the camera moves" and any pixel scroll throws it away. `ScrollingLayerSnapshot` caches the view **plus a margin on each axis**: the buffer represents the world rectangle around the captured view, one byte per pixel in the same 8bpp logical format as the framebuffer. A camera delta that stays inside the margin is a row copy out of the buffer instead of a full background redraw, and a delta just past the margin slides the buffer instead of recapturing it.

#### Buffer and DRAM cost

| Item | Value |
|---|---|
| Buffer | `(viewWidth + 2 × marginX) × (viewHeight + 2 × marginY)` bytes of internal DRAM, reserved with `std::malloc` |
| Where | `allocateForLogicalSize()` / `allocateForRenderer()` in `Scene::init()` — never in the game loop |
| Recommended margin | `ScrollingLayerSnapshot::kRecommendedMargin` = `16` px per axis |
| Accepted margins | `0 ≤ margin ≤ view / 2` per axis, and not both `0`; a `0` on one axis is the horizontal- or vertical-only mode |
| S3, 128×128, M=16 | 160×160 = **25,600 B** on top of the 16,384 B framebuffer |
| ESP32 classic, 320×240 | **Not supported** (below) |

The ESP32 classic at 320×240 cannot serve this pixel snapshot. After `Engine::init()` the largest contiguous block measured **59,380 B** (`maxAlloc`), while the smallest useful buffer at that view — 322×240 at `M=1`, horizontal only — is 77,280 B, and the view plus a symmetric margin of 16 is 95,744 B. `allocate...` therefore fails there and the scene keeps drawing its background as before. A source-level (tile-index) variant for that board is separate future work; this class does not implement it.

#### Methods

| Method | Contract |
|---|---|
| `allocateForLogicalSize(w, h, mx, my)`, `allocateForRenderer(renderer, mx, my)` | Reserves the buffer. `[[nodiscard]]`: `false` on invalid geometry or failed allocation, after which every call reports "unavailable" |
| `capture(renderer, camX, camY, ctx)` | Cold capture, drawn in view-sized panels. Leaves the view on the framebuffer and marked dirty, with the incoming display offset restored |
| `restore(renderer, camX, camY)` | Row copy of the view out of the buffer; marks the repainted `W×H` |
| `recenter(renderer, camX, camY, ctx)` | Slides the buffer with `memmove` and redraws the exposed strip; same closing contract as `capture()` |
| `canRestore(camX, camY)` | True when the camera delta fits the margin |
| `invalidate()` | Forces the next `restore()` to report cold |
| `isValid()`, `reservedByteCount()` | Capture state, and the bytes reserved — the DRAM line the scene declares |
| `adviseFramebufferBeforeBeginFrame(renderer, camX, camY)` | Suppresses the `beginFrame()` clear on the frames `restore()` will cover |
| `clear()` | Releases the buffer |

#### Camera delta rule

`Δ = camera − capture camera`, integer, evaluated per axis:

| `\|Δ\|` | Caller does | Cost |
|---|---|---|
| `0` … `M` (delta 0 included) | `restore()` | one copy per view row, nothing drawn |
| `M + 1` … `2 × M` | `recenter()` | `memmove` plus up to two strip draws per axis, four on a diagonal |
| more than `2 × M` | `capture()` | up to four view-sized panel draws (2 per axis), each preceded by a clear of the logical framebuffer |

`restore()` returns `false` outside the margin. `recenter()` returns `false` both inside the margin (that is `restore()`'s case) and beyond `2 × M` (that is `capture()`'s); both are branch selectors, not errors.

#### Caller idiom

```cpp
// Scene::adviseFramebufferBeforeBeginFrame(), before Renderer::beginFrame().
scrolling_.adviseFramebufferBeforeBeginFrame(renderer, cameraX, cameraY);

// Scene::draw(), after beginFrame(), before anything dynamic. `drawStaticLayers`
// is the scene's `static void (void*, Renderer&)` callback.
const ScrollingLayerDrawContext ctx{this, &Scene::drawStaticLayers};
if (!scrolling_.restore(renderer, cameraX, cameraY) &&
    !scrolling_.recenter(renderer, cameraX, cameraY, ctx) &&
    !scrolling_.capture(renderer, cameraX, cameraY, ctx)) {
    // Not allocated (classic 320x240, a driver with no 8bpp framebuffer), or
    // the capture failed: draw the static layer with the normal path, exactly
    // as before the flag existed. Every method above reports false in that
    // state, so the layer is never simply missing.
    drawMyStaticLayers(renderer);
}
// Dynamic actors draw on top, exactly as they did without the snapshot.
```

The static layers are drawn through `ScrollingLayerDrawContext` — a `void* user` plus a `void (*drawStaticLayers)(void*, Renderer&)` function pointer — and only when capturing or recentring. The class never draws anything itself and never needs to know what it caches.

#### Invalidation is the caller's job

The buffer stores 8bpp palette indices, so anything that changes what the same world coordinate draws makes it stale, and the class cannot detect any of it:

- a palette change after the capture;
- a `runtimeMask` change that hides or reveals tiles;
- a tile animation stepping inside the captured region;
- a scene change, meaning a different static layer.

Call `invalidate()` for each. The class detects only geometry: a logical resolution change since allocation makes `capture()`/`restore()`/`recenter()` refuse, and a camera delta outside the supporting range makes `restore()` or `recenter()` refuse so the caller captures.

#### First frame after capture or recenter is a full present

Both leave the view on the framebuffer and mark the whole `W×H` in the dirty grid, so the caller keeps the usual "static → capture → dynamic" order with no repair step. The declared consequence is that the frame after either one is a full present.

#### What it buys, and what it does not

It removes the per-frame background draw, not the present: while the camera scrolls every cell changes, so the dirty grid stays fully dirty and `present()` still sends the whole frame. On a bus-bound panel the gain is CPU headroom for physics, audio or more entities — not FPS. A camera that oscillates around `M + 1` recenters almost every frame and is the bad case this class does not fix.

#### One snapshot mechanism per scene

`ScrollingLayerSnapshot`, `StaticLayerSnapshot` and `StaticTilemapLayerCache` cache the same framebuffer and suppress the same `beginFrame()` clear. They are alternatives, never complements.

#### Flag off

With `PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT=0` the class is still declared and every method is a no-op, or returns `false`/`0`, so a caller compiles unchanged; the implementation is `#if`-compiled out of the translation unit and behavior is identical to before the feature existed. `Renderer::markScrollingSnapshotRect()` — the dirty-mark entry the class uses after it repaints outside the draw paths — is declared only while the flag is on.

## Key Concepts

### Camera2D

Manages the viewport and scrolling of the game world. Handles coordinate transformations and target following with configurable dead zones.

### CameraEffectsSystem

*(Requires `PIXELROOT32_ENABLE_CAMERA_EFFECTS=1`)*

Manages up to 4 simultaneous camera effects with round-robin insertion. Effects are updated each frame and the summed offset is retrieved via `getOffset()` for application to a Camera2D.

**Effect Types**:

| Type | Description | Use Case |
|------|-------------|----------|
| `Shake` | Random oscillation with amplitude | Explosions, impacts, earthquakes |
| `Punch` | Directional impulse with linear decay | Hits, kicks, knockback |
| `Offset` | Constant displacement for duration | Camera lerp, recoil |

**API**:

```cpp
#include <CameraEffects.h>

using namespace pixelroot32::graphics;

// Initialize
CameraEffectsSystem effects;

// Trigger effects
effects.triggerShake(2.0f, 200);                    // amplitude, duration (ms)
effects.triggerPunch(3.0f, 150, Vector2(-1, 0));   // amp, dur, direction
effects.triggerOffset(4.0f, 100);                   // amplitude, duration

// Update (call each frame)
effects.update(deltaTime);

// Get offset (apply to Camera2D)
if (effects.hasActiveEffects()) {
    math::Vector2 offset = effects.getOffset();
    camera.applyWithEffect(renderer, offset);
}

// Cancel all effects
effects.cancelAll();
```

**Performance**:
- Zero heap allocation (`std::array<EffectSlot, 4>`)
- Fast early-out via `hasActiveEffects()`
- Shake uses Xorshift32 random (pure integer math, no floats)
- Stub implementation when disabled (zero overhead)

**Feature Gate**:
```ini
; platformio.ini
build_flags =
    -DPIXELROOT32_ENABLE_CAMERA_EFFECTS=1
```

When disabled, `CameraEffectsSystem` becomes a no-op stub — all methods return zero/empty, no RAM or CPU cost.

### Color and Palettes

The engine supports indexed colors via the `Color` enumeration.
- **PaletteType**: `PR32`, `NES`, `GB`, `GBC`, `PICO8`.
- Supports single palette mode or dual palette mode (separate background and sprite palettes).

### Font System

Uses a native bitmap font system via 1bpp sprites (`struct Font`).
- **`FONT_5X7`**: A built-in 5x7 pixel bitmap font (ASCII 32-126), plus an optional
  Latin-1 supplement (`á é í ó ú ü ñ Á É Í Ó Ú Ü Ñ ¿ ¡ « » º` and the reserved
  `0xA0-0xFF` range for future glyphs) gated behind `PIXELROOT32_ENABLE_FONT_LATIN1`
  (off by default). With the flag off, accented UTF-8 characters still measure and
  advance one cell each -- they just render blank.
- `FontManager` manages the active default font and text width calculations.

### Sprite Structures

- **`Sprite`**: Compact 1bpp monochrome bitmap descriptor.
- **`Sprite2bpp` / `Sprite4bpp`**: Packed multi-color sprites with a local palette (requires compile flags).
- **`SpriteLayer` / `MultiSprite`**: Layered multi-color sprites built from monochrome layers.

### TileMaps

Generic descriptors for tile-based backgrounds, instantiated as `TileMap` (1bpp), `TileMap2bpp`, or `TileMap4bpp`. 
- **Dimensions**: `width` and `height` are `uint16_t` tile counts, so a room may exceed 255 tiles on either axis; row stride and the optional `runtimeMask` are computed from that width.
- **Tilemap rendering notes**: `drawTileMap` always applies viewport culling. For static 4bpp reuse, see `StaticTilemapLayerCache`.

### Tile Animation System

Enables frame-based tile animations (water, lava, fire) while maintaining static tilemap data. Pacing uses high-resolution wall time so animations stay correct regardless of frame skipping. 
- A `TileAnimationManager` computes the `VisualSignature` to inform the scene if a redraw is necessary.

### Dirty Region System

The Dirty Region System provides selective framebuffer clearing to reduce unnecessary `memset` operations when most of the screen stays unchanged.

- **`DirtyGrid`** (requires `PIXELROOT32_ENABLE_DIRTY_REGIONS=1`): Double-buffer design with `prev` and `curr` bit-packed grids of 8×8 pixel cells. Each cell tracks whether it was drawn to in the current frame.

- **`LayerType`** (in `include/graphics/Renderer.h`): Classifies tilemaps to enable selective tracking:
  - `LayerType::Static`: Background layers that rarely change. The system tracks dirty cells, but the layer itself doesn't mark cells as dirty.
  - `LayerType::Dynamic`: Sprites, particles, and UI that move every frame. These mark their occupied cells as dirty.

- **`forceFullRedraw()`**: Call this when a full framebuffer clear is required (scene transitions, pause menus, camera jumps). Resets the dirty grid state and synchronizes the internal bit buffer.

- **`TilemapSpriteDirtyMode`**: Controls per-sprite dirty marking behavior. Use `SuppressPerSpriteBoundsMark` for static or selectively-animated tilemaps to avoid marking cells as dirty unnecessarily.

- **Debug overlay** (`setDebugDirtyCellOverlay`): Visualizes dirty cells on screen for debugging. Requires `PIXELROOT32_DEBUG_MODE=1`.

- **Compile flag**: `PIXELROOT32_ENABLE_DIRTY_REGIONS` (default: disabled). RAM cost: both buffers together, with each cell row padded to a whole byte — 60 bytes for 120×120, 240 for 240×240, 300 for 320×240.

> **Tip:** Use `LayerType::Static` for backgrounds that don't change—avoids unnecessary dirty cell marking.

### Partial Present

`PIXELROOT32_ENABLE_PARTIAL_PRESENT` (default `0`) sends only the rows the frame touched. `Renderer::presentPartial()` builds at most 8 row bands (`PresentBands::kMaxBands`) from the union of the current frame's marks and the previous frame's, then the driver opens one address window per band. It falls back to a full frame when the bands cover `kFullFrameThreshold` (0.75) or more of the frame height, when the grid is fully dirty, or when nothing was marked, and it is refused on any frame that drew a `LayerType::Static` tilemap layer. It requires `PIXELROOT32_ENABLE_DIRTY_REGIONS=1` (otherwise it is a silent no-op), needs a row-addressable driver (`TFT_eSPI_Drawer`), and adds no RAM.

### Tile Attribute System

Provides runtime access to custom metadata attached to tiles. Attributes are stored in Flash memory on the ESP32.

> [!IMPORTANT]
> Since attributes are stored in Flash memory on ESP32, you must use **`PIXELROOT32_STRCMP_P`** or **`PIXELROOT32_MEMCPY_P`** to compare or copy the returned values.

### Particle System

*(Requires `PIXELROOT32_ENABLE_PARTICLES=1`)*
Provides lightweight visual effects using a fixed-size pool of `Particle` objects. Managed by a `ParticleEmitter` entity.
- **ParticlePresets**: Predefined configs (`Fire`, `Explosion`, `Sparks`, `Smoke`, `Dust`).

### SpriteAnimation

Lightweight, step-based animation controller for advancing through an array of `SpriteAnimationFrame`.

### DrawSurface / BaseDrawSurface

Abstract interfaces for platform-specific drawing operations (e.g., `SDL2_Drawer`, `TFT_eSPI_Drawer`).

An 8bpp surface expands its bytes with the driver's own RGB332 table by default. `setPalette8(const uint16_t* lut565)` installs a caller-supplied 256-entry RGB565 table instead, so a scene whose bytes are palette indices (rather than colours) presents its own palette; `nullptr` restores the default, drivers without an 8-bit buffer ignore the call, and the caller keeps ownership of the table.

### TransitionEffect

*(Requires `PIXELROOT32_ENABLE_SCENE_TRANSITIONS=1`)*

Provides scene transition effects (Fade and Iris) for smooth visual transitions between scenes. Uses direct 8bpp buffer access for zero-allocation, ESP32-friendly implementation.

**Transition Types**:

| Type | Method | Description |
|------|--------|-------------|
| `Fade` | Palette manipulation | Smooth global dimming via 256-byte LUT |
| `Iris` | Buffer circle | Circular wipe using squared-distance test |

**API**:

```cpp
#include <TransitionEffect.h>

using namespace pixelroot32::graphics;

// Create effect
TransitionEffect effect;

// Start transition
effect.begin(TransitionType::Fade, 500, TransitionDirection::Out);

// Update (call each frame)
effect.update(deltaTime);

// Apply to buffer
if (effect.isActive()) {
    uint8_t* buffer = surface->getSpriteBuffer();
    effect.apply(buffer, logicalWidth, logicalHeight);
}

// Check completion
if (effect.isComplete()) {
    // Transition finished
}

// Iris customization
effect.setIrisCenter(64, 64);  // Set circle center
```

**Performance**:
- Fade: ~2-4% frame budget (LUT lookup per pixel)
- Iris: ~2.8% frame budget (squared-distance test, no sqrt)
- Zero heap allocation (256-byte LUT on stack)
- Direct buffer access via `getSpriteBuffer()`

**Feature Gate**:
```ini
; platformio.ini
build_flags =
    -DPIXELROOT32_ENABLE_SCENE_TRANSITIONS=1
```

When disabled, `TransitionEffect` becomes a no-op stub — all methods are safe to call but do nothing.

See [Scene Management Guide](../guide/scenes.md#level-transitions-built-in) for usage examples.

## Related Types

- `Renderer` → `include/graphics/Renderer.h`
- `Camera2D` → `include/graphics/Camera2D.h`
- `CameraEffectsSystem` → `include/graphics/CameraEffects.h`
- `TransitionEffect` → `include/graphics/TransitionEffect.h`
- `ScrollingLayerSnapshot`, `ScrollingLayerDrawContext` → `include/graphics/ScrollingLayerSnapshot.h`
- `Color`, `PaletteType` → `include/graphics/Color.h`
- `Font`, `FontManager` → `include/graphics/FontManager.h`
- `Sprite`, `TileMap` → `include/graphics/Renderer.h`
- `DirtyGrid` → `include/graphics/DirtyGrid.h`
- `LayerType` → `include/graphics/Renderer.h`
- `ParticleEmitter`, `ParticleConfig` → `include/graphics/particles/ParticleEmitter.h`
- `TileAnimationManager` → `include/graphics/TileAnimation.h`

## Related Documentation

- [API Reference](index.md) - Main index
- [Core Module](core.md) - Engine, Entity, Scene
- [Physics Module](physics.md) - Collision system
- [UI Module](ui.md) - User interface system