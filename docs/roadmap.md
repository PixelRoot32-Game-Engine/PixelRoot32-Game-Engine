# Roadmap

Full roadmap for PixelRoot32 Game Engine — planned, in-progress and completed work.

## Planned

- 💾 **Persistence (Save/Load), remaining adapters**: the module ships in [1.14.0](../CHANGELOG.md) and its opt-in microSD slot adapter shipped in [1.16.0](../CHANGELOG.md) (see Completed Features). Still planned: an external I2C EEPROM adapter (the Arduino-ESP32 `EEPROM` library is itself emulated on NVS, so only an external chip is a distinct backend), an `IFileStore` for streaming files on SD, a raw-partition slot store for large saves, and a mirrored slot store for backups.
- 🔊 **Audio Coprocessor Module**: Optional dual-ESP32 architecture that offloads audio synthesis to a dedicated ESP32-C3 via SPI, improving game performance while remaining fully backward compatible.
- 💬 **Dialog System, post-MVP**: The MVP (`TextLayout`, `DialogRunner`, `DialogBox`, `examples/dialog`) ships in 1.11.0. Each item below is additive and is waiting for a game to need it:
  - per-character text reveal and per-character sound;
  - a text ID table for localization, with scripts authored in the Tool Suite.

## Completed Features

- **2D render baseline and scroll-aware snapshot**: per-frame render telemetry with `tools/render_baseline_probe`, an opt-in partial present by row bands (`PIXELROOT32_ENABLE_PARTIAL_PRESENT`), a scene-change full redraw that keeps the static snapshot correct under partial present, a non-blocking logger, the debug pixel counter (`PIXELROOT32_ENABLE_PIXEL_COUNTER`) and the opt-in `ScrollingLayerSnapshot` (`PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT`, S3 128x128; the classic 320x240 cannot allocate the buffer). Shipped in [1.17.0](../CHANGELOG.md); the same release builds on Arduino core 4.0.0 (IDF 6.1). ✅

- ✅ **Persistence (Save/Load)**: the optional `pixelroot32::persistence` module (`PIXELROOT32_ENABLE_PERSISTENCE`, default off) separates storage models from media. `IKeyValueStore` (settings) and `ISlotStore` (save slots) ship with NVS adapters on ESP32, an opt-in microSD slot adapter (`SdSlotStore`, `PIXELROOT32_ENABLE_SD_STORAGE`), host-file adapters on native and memory adapters for tests, plus a CRC-checked record envelope and `PersistenceService`; see the [persistence guide](guide/persistence.md). The module shipped in [1.14.0](../CHANGELOG.md); the microSD adapter shipped in [1.16.0](../CHANGELOG.md).

- ✅ **ESP-NOW Networking Module**: Optional peer-to-peer communication layer for local multiplayer and device synchronization. Provides packet abstraction, Scene event integration, optional reliability (ACK/retry), and deterministic state sync. Shipped in [1.13.0](../CHANGELOG.md), with `examples/esp_now` (counter) and `examples/esp_now_ping` (tagged custom messages); the commit/reveal dice prototype now lives in PixelRoot32-Demo-Projects as `networking/esp_now_dice`.
- ✅ **Speaker portraits (`DialogLine::portrait`)**: optional 1bpp flash sprite per line, top-left by default or top-right with `kLineFlagPortraitRight`; text column shifts and narrows, runner untouched. Third post-MVP dialog item. Shipped in [1.12.0](../CHANGELOG.md).
- ✅ **Multi-column dialog option rows (`DialogChoice::detail`)**: optional right-aligned second column per choice (e.g. a price) with per-column colour (`inkDetail`/`inkDetailSelected`); null detail preserves single-column geometry, runner untouched. Second post-MVP dialog item. Shipped in [1.12.0](../CHANGELOG.md).
- ✅ **Conditional dialog options (`ChoiceFilterFn`)**: a game-supplied visibility predicate bound via `DialogRunner::setChoiceFilter()` hides disqualified options; indices compact over the visible set, `refreshChoices()` renormalizes the selection, `DialogBox` inherits it with no changes. First post-MVP dialog item. Shipped in [1.12.0](../CHANGELOG.md).
- ✅ **Multi-color portraits, fixed portrait box, text-column caret**: `DialogLine` carries 2bpp/4bpp faces resolved through `portraitPaletteSlot` (priority 4bpp, then 2bpp, then 1bpp; a compiled-out format reads as absent), `DialogBoxStyle` gains `portraitsEnabled` and a closed `portraitSize` box (16/24/32 — over-box faces are ignored, never drawn), and the selection caret draws at the text column (`Layout::caretX`) so it never overlaps a left-side face. Demonstrated in `examples/dialog` (Size32 NES-style faces). Shipped in [1.12.0](../CHANGELOG.md).
- ✅ **AABB-vs-segment collision**: `CollisionShape::SEGMENT` now collides with AABB bodies too, not just circles (issue #241 scope) — crates rest and bounce on ramps via an AABB-vs-segment narrow-phase contact (closest point on the segment to the box center, clamped to the box, reusing the circle-vs-segment normal logic), with `checkCollision` coverage and unit tests in `test/unit/test_collision_segments/`. Shipped in [1.12.0](../CHANGELOG.md).
- ✅ **Cell-to-Screen Projection**: Isometric and oblique views as `ProjectionSpec` values, with projected tilemap drawing. Shipped in [1.10.0](../CHANGELOG.md).
- ✅ **Gameplay Framework**: Grid space, state machines, object pools, event bus, interaction triggers, room graphs, camera tweens, depth sorting and spatial queries — every capability opt-in behind its own `PIXELROOT32_ENABLE_*` flag. Shipped in [1.9.0](../CHANGELOG.md).
- ✅ **Spatial Partitioning (Uniform Grid)**: Optional collision optimization system that divides the world into fixed-size grid cells to reduce collision checks.
- ✅ **Advanced Physics System (Flat Solver)**: Godot-like Kinematic/Rigid actors, stable stacking, and iterative collision resolution.
- ✅ **Moving Platform Support**: Kinematic floor velocity inheritance and platform-aware character movement.
- ✅ **Custom Hitboxes**: Independent hitbox sizing and offsets for gameplay collision tuning.
- ✅ **Scene Transition System**: Fade, Iris, and Diagonal Wipe transitions with configurable animation behavior.
- ✅ **Camera Effects System**: Deterministic shake, punch, and offset effects optimized for ESP32.
- ✅ **Dual Numeric Backend (Float / Fixed-Point)**: Support for ESP32 variants without FPU (C3, C2, C6).
- ✅ **u8g2 Support**: Support for monochrome OLEDs (SSD1306, SH1106).
- ✅ **Native Bitmap Font System**: Font system based on 1bpp sprites.
- ✅ **UI Layout System**: Automatic layouts (Vertical, Horizontal, Grid, Panel, Anchor, Padding).
- ✅ **Tile Animation System**: O(1) frame resolution for tile-based animations with zero-allocation policy.
- ✅ **Multi-Palette Graphics**: Per-cell palette indexing for tilemaps and sprites.
- ✅ **One-Way Platform Collision**: Jump-through platforms with spatial crossing detection.
- ✅ **Modular Compilation**: `PIXELROOT32_ENABLE_*` flags for conditional subsystem inclusion.
- ✅ **Unified Logging System**: Cross-platform `log()` abstraction with `PIXELROOT32_DEBUG_MODE`.
- ✅ **Touch Screen Support**: `UITouchButton`, `UITouchCheckbox`, and `UITouchSlider`.
- ✅ **4+4 Audio Voice Partition**: Melodic sequencer tracks (slots 0–3) isolated from percussion/SFX (slots 4–7) with subpool-limited voice stealing.
- ✅ **Advanced SFX Synthesis**: Looping SFX, noise period sweep, Linear/Exponential curves, duty/pitch breakpoint envelopes, and header-only `playSfxBank` (additive `AudioEvent` ABI).
- ✅ **Shared APU Library**: The synthesis core lives in [PixelRoot32-APU](https://github.com/PixelRoot32-Game-Engine/PixelRoot32-APU), shared with the PixelRoot32 Tool Suite — one ABI source, byte-identical preview/export audio.
- ✅ **TileMap Editor**: Specialized tool to design environments with C++ export. [PixelRoot32 Tool Suite](https://pixelroot32.com).

## Navigation

- [Home](../README.md)
- [Guide](./guide/) - User guides and how-to documentation
