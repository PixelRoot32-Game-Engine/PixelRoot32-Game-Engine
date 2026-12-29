# Changelog

All notable changes to this project will be documented in this file.

# Unreleased

### Added

* **Banded-present telemetry field**: `FrameTelemetry::presentedBanded` and `core::telemetry::notePresentBanded()` report whether a frame was sent as row bands or as the full window. `tools/render_baseline_probe` prints `band=`/`full=` per window and gains a `static_rebuild` scene that keeps a `StaticTilemapLayerCache` rebuilding every frame, plus `esp32dev_pp_off` and `esp32s3_pp_off` envs for the partial-present off/on comparison.

### Changed

* **Wide tilemaps (`TileMapGeneric::width`/`height` are `uint16_t`)**: both dimensions were `uint8_t` (max 255 tiles), which silently truncated the row stride and viewport culling of rooms wider or taller than 255 tiles. `drawTileMap` (1bpp/2bpp/4bpp and the projected path), `ProjectedMapBounds`, `StaticTilemapLayerCache` and the `runtimeMask` lookups already compute in `int`, so they honor the widened fields unchanged; `sizeof(TileMapGeneric)` is unchanged on 32-bit and 64-bit targets. Source compatible: existing width/height assignments compile and behave as before, so no migration guide is required.

### Fixed

* **Static-init log crash on Arduino core 4.0.0**: `TFT_eSPI_Drawer::setRotation()` emitted its profiling line before the `hardwareReady_` guard, so `DisplayConfig`'s static constructor reached `Serial.print()` before the runtime had initialized it and panicked (`LoadProhibited`). The line now waits until after `init()` like the panel call itself.

# 1.17.0

A minor release: the 2D render baseline and the opt-in scroll-aware static layer snapshot. Per-frame render telemetry, optional row-band partial present on top of the dirty grid, a scene-change full redraw that keeps `StaticLayerSnapshot` correct under partial present, a logger that never blocks the frame loop, and a snapshot that survives a scrolling camera. It also restores toolchain compatibility: the engine builds on Arduino core 4.0.0 (IDF 6.1) again, and the TFT_eSPI dependency is pinned to a tagged fork instead of a moving branch.

### Added

* **Render telemetry (`PIXELROOT32_ENABLE_RENDER_TELEMETRY`, default `0`)**: `core::telemetry` collects one record per frame (update, draw, clear, present, the driver's bus stages and the dirty coverage) and hands it to an application sink, so a harness can print one aligned row per second. Off by default and removed by `--gc-sections`; on, it reuses the profiler's microsecond marks instead of reading the clock twice. `tools/render_baseline_probe` is the reference harness (three scenes, per-board envs, CSV rows).

* **Partial present by row bands (`PIXELROOT32_ENABLE_PARTIAL_PRESENT`, default `0`)**: on top of `PIXELROOT32_ENABLE_DIRTY_REGIONS`, `Renderer::presentPartial()` sends only the rows the frame touched instead of the whole window, which is the dominant cost on the SPI panels this engine targets. `graphics/PresentBands` folds the dirty grid into at most eight row spans and falls back to a full present past 75% coverage or on any frame that draws a `LayerType::Static` layer. The 1:1 path is verified on both test boards and the fractional `yLUT` path on the S3 at 1.28x; the 2x fast path is implemented but is not exercised by the current probe envs. `examples/camera` ships off/on envs for the classic ILI9341 and the S3 ST7735 boards.

* **`DirtyGrid::getTotalBytes()`**: the total allocated bytes (prev + curr), pinned by tests at 60 B for 120x120, 240 B for 240x240 and 300 B for 320x240.

* **Scroll-aware static layer snapshot (`PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT`, default `0`)**: `graphics::ScrollingLayerSnapshot` keeps a static background from being redrawn while the camera pixel-scrolls. `StaticTilemapLayerCache` rebuilds as soon as the camera sample changes and `StaticLayerSnapshot` asks the caller to invalidate on any camera move, so both are thrown away by exactly the case this class targets: it caches the logical view **plus a margin on each axis** (`kRecommendedMargin` = 16 px) as 8bpp bytes, anchored to the camera position of the capture. `restore()` serves a delta of `|Δ| ≤ margin` per axis with a row copy out of the buffer (delta 0 included), `recenter()` serves `margin + 1 … 2 × margin` with a `memmove` of the overlap plus a redraw of the exposed strip (up to two view-sized draws per axis, four on the diagonal), and anything larger falls back to `capture()`, which fills the buffer in view-sized panels (up to four, each preceded by a logical framebuffer clear). All three leave the view on the framebuffer and marked in the dirty grid, and `capture()`/`recenter()` restore the caller's display offset, so the frame after either is a full present and the scene carries on drawing its dynamics with no repair step. The buffer costs `(W + 2·Mx) × (H + 2·My)` bytes of internal DRAM reserved with `std::malloc` in `Scene::init()` — **25,600 B** at 128×128 with margin 16 against a 16,384 B framebuffer — and the 320×240 classic is **not supported**: after `Engine::init()` the largest contiguous block measured on that board is 59,380 B while the smallest useful buffer there (322×240, `M=1`, horizontal only) is 77,280 B, so `allocate...` returns `false` and the scene keeps drawing normally. Invalidation stays the caller's job and is documented as such: a palette change, a `runtimeMask` change, an animated tile inside the captured region or a scene change all need `invalidate()`, because the buffer stores palette indices and the class cannot see what it holds. It is an alternative to the other two caches, never a complement, and it removes the background draw (`dwork`), not the present — while scrolling every cell is dirty, so the frame transfer is unchanged and the flag does not raise FPS. With the flag off the class is still declared and every method is a no-op, or returns `false`/`0`, and the implementation is compiled out of the translation unit; the `Renderer::markScrollingSnapshotRect()` dirty-mark entry exists only with the flag on. Pinned by `native_test_scrolling_snapshot`; measured on the S3 at 128×128 with M=16 (60 s per arm): Draw 1,945 → 483 µs (−75.2 %), FPS 119 → 139, Present 6,505 → 6,735 µs (the bus stays the wall).

### Fixed

* **A scene change forces a full redraw**: a warm `StaticLayerSnapshot` restored on the first frame of a scene used to be presented by bands while the previous scene's dirty marks drove the selective restore, leaving the re-entered scene's static layer off the panel. `SceneManager` now exposes a monotonic scene generation and `Engine::draw()` forces `Renderer::forceFullRedraw()` when it changes; steady-state frames keep their bands. Eight pixel tests pin scene re-entry, post-switch banding, `popScene` and the no-snapshot switch.

* **The dirty grid covers a partial edge cell**: `DirtyGrid::init` rounds the cell count up, so a logical width that is not a multiple of eight no longer leaves the right/bottom strip out of the selective clear and the partial present.

* **The logger never blocks the frame loop**: on USB CDC `platformPrint` writes bounded chunks while `Serial.availableForWrite()` allows and drops the rest, while UART keeps whole lines. A host that stops reading no longer freezes the render loop.

* **`examples` CI on Arduino core 4.0.0 (IDF 6.1)**: `platform = espressif32` is unpinned, and platform 9.0.0 now resolves Arduino core 4.0.0, which removed both the `VSPI_HOST`/`HSPI_HOST` aliases and the legacy `driver/i2s.h` driver. `Gperez88/TFT_eSPI` is patched to use `SPI2_HOST`/`SPI3_HOST` on IDF >= 5 and keep the legacy names below it, and is pinned to `v2.5.43-pr32.1` in `library.json` and `examples/apu_profiles`. `ESP32_I2S_AudioBackend` now selects the driver the core ships and uses either the legacy `i2s_*` API or the `i2s_std` channel API with the same mono-right output, the same block-derived DMA ring and the same blocking-write pacing.

* **Internal DAC audio on Arduino core 4.0.0**: the backend uses the legacy I2S built-in-DAC mode, removed in IDF 6.1, so `PIXELROOT32_USE_DAC_AUDIO` is no longer defined on Arduino core 4.0.0 (IDF 6). Core 3.x still ships the deprecated legacy driver and keeps the backend, and forcing it on a core without that driver now fails with an explicit error.

* **Boot on Arduino core 4.0.0**: `DisplayConfig` applies the rotation during static initialization, before any SPI bus exists. `TFT_eSPI_Drawer::setRotation()` now stores the value and defers the panel call to `init()`, which core 4.x requires - it asserted in `SPIClass::beginTransaction()` on a bus that was never begun. Arduino core 2.x behavior is unchanged.

### Documentation

* Partial present, render telemetry, the static-layer caches, the scene-change contract and the logger transport split are documented in the API, architecture and rendering guides; the stale logging macro, `MAX_LAYERS`/`MAX_ENTITIES` defaults and `TILE_ANIMATIONS` default were corrected.

* **Platform memory and capability docs corrected**: `docs/architecture/layer-abstraction.md` and `docs/architecture/layer-hardware.md` documented `PlatformCapabilities` fields the struct does not have (`totalSRAM`, `hasPSRAM`, `hasFPU`), and `docs/api/platform.md` documented a `PR32_MALLOC_PSRAM`/`PR32_MALLOC_DMA`/`PR32_FREE` allocator that does not exist — `include/platforms/PlatformMemory.h` is a set of Flash access macros (`PROGMEM`, `pgm_read_*`, `_P`) and the engine has no PSRAM path. The pages now list the real fields (`hasDualCore`, `hasWifi`, `hasBluetooth`, `coreCount`, `audioCoreId`, `mainCoreId`, `audioPriority`, `detect()`), state that heap figures come from `ESP.getFreeHeap()`/`ESP.getHeapSize()` in debug builds, and document the Flash macros that do exist. The scrolling-layer snapshot is documented in the graphics API, the driver and architecture pages, the rendering guide, the ESP32 performance guide and the configuration/index flag tables.

# 1.16.0

A minor release: an opt-in microSD backend for the persistence module, plus build tooling: native builds resolve the host's SDL2 instead of committing per-OS flags, and the `native_test` environment builds and instruments coverage on macOS.

### Added

* **Save slots on a microSD card (`PIXELROOT32_ENABLE_SD_STORAGE`)**: `persistence::SdSlotStore` (an `ISlotStore`, ESP32 only) keeps one FAT file per slot at `<rootDir>/<prefix>/<i>.slot` and mounts from a plain-data `SdConfig` (`SPIClass* spi`, `sck`/`miso`/`mosi`/`cs` with `-1` = bus default, and `frequencyHz`), so the adapter carries no board pin and no board assumption. The flag defaults to `0`, and the build fails with an explicit `#error` when it is on without `PIXELROOT32_ENABLE_PERSISTENCE=1` or on a target that is not ESP32. `init()` brings up the bus, mounts the card and creates the directory without ever formatting or erasing; a missing or unmountable card answers `Unavailable` and leaves the saves role unbound, so a game boots and keeps running on defaults. Calling `init()` again after the card was removed probes the store directory and mounts again (`SD.end()` first, because `SDFS::begin()` is a no-op while a volume is registered); a removal itself is not visible up front, since the Arduino `SD` library caches the card type at mount, so the first access after pulling the card answers `IoError`/`NotFound`. Replace-or-keep is temp file, flush, remove, rename, because FAT cannot rename over an existing file: a power loss keeps the old record, leaves the new one, leaves a torn record that `RecordCodec` rejects as `Corrupt`, or - when it lands between the removal and the rename - an empty slot (`NotFound`). There is no `commit()`, and the adapter never reads a timestamp: FAT has no date before 1980, so card files show 1980 until the game calls `configTime()` or copies the time from an RTC. Verified on the CYD (ESP32-2432S028R, 32 GB FAT32) by the shared contract suite, by an opt-in `esp32sd` build of `examples/persistence` that keeps settings in NVS and moves save slots to the card, and by an interactive hot-swap stage in `tools/persist_sd_smoke` that asks over serial for the card to be pulled and reinserted and checks the re-mount (and a record seeded before the removal) without a reboot.

* **`examples/platformer`, the three physics actors in a platformer**: a single-screen 240x240 level where `KinematicActor` is the character, `RigidActor` the crates and `StaticActor` the level itself, so the actor types and the collision matrix that connects them are shown in the scene they were designed for instead of a sandbox. It uses `setOneWay(true)` for the platforms (where `examples/camera` swaps the player's mask per frame to get the same behaviour), states each type's layer and mask on both sides in `GameLayers.h`, and documents the two gravity paths - 400 units/s^2 integrated by `PlayerCharacter` against the fixed 200 inside `RigidActor::integrate()`, compensated with `setGravityScale(2.0f)`. It ships `native` and `esp32dev` environments and turns off audio, particles, the UI system, camera effects, camera tweens and scene transitions; the README maps every actor to its Godot counterpart (`CharacterBody2D`, `RigidBody2D`, `StaticBody2D`, `Area2D`). Listed in the examples catalogue, the root README, the scene tutorial and this changelog; `CONTRIBUTING.md` now states the example count it had drifted away from.

### Removed

* **`examples/esp_now_dice`, with its two unit suites (`test/unit/test_esp_now_dice/` and `test/unit/test_esp_now_dice_protocol/`)**: the commit/reveal dice duel is a finished game and now lives in [PixelRoot32-Demo-Projects](https://github.com/PixelRoot32-Game-Engine/PixelRoot32-Demo-Projects/tree/main/networking/esp_now_dice), which is what that repository is for. The other two ESP-NOW examples still ship here - `esp_now` for the shared counter and `esp_now_ping` for tagged custom messages - so the module keeps a minimal reference and a custom-message one. No engine symbol changes: the deleted tests covered the example's own `DiceDuel`/`DiceProtocol` headers, and the examples workflow's catalogue check now validates a smaller set.

### Fixed

* **Native builds resolve the host's SDL2 paths instead of carrying per-OS flags**: the examples and `[base_native]` committed the Windows/MSYS2 include and library paths with the macOS Homebrew ones commented out, so a native build needed hand editing; on macOS it failed with `SDL2/SDL.h: file not found`, and `-mconsole` is an option clang rejects. `scripts/platformio_native_sdl2.py` now detects the host prefix (Homebrew, MSYS2, or the default search path) and applies `-mconsole` only on Windows. `-Wl,--gc-sections` moves to `[base_esp32]`, the only section whose linker accepts it; every `esp32_*` environment extends that section, so their flags are unchanged.

* **`native_test` builds and reports coverage on macOS**: the environment hardcoded `--coverage -lgcov` for every host, and Apple's clang has no `libgcov`, so linking failed. `scripts/platformio_native_coverage.py` adds `--coverage` to the build and link flags (clang needs the link flag to pull in its profiling runtime) and `-lgcov` only off Darwin, where GCC and MinGW do not link it implicitly. Linux CI keeps `-lgcov`, which `lcov` depends on, and the derived `native_test_*` environments inherit both scripts.

### Documentation

* **Running an example on the native platform**: `pio run -e native` only builds, and `-t upload` executes the binary and returns its exit code, so killing the game reports a failed task while closing the window exits cleanly. The examples README shows the build-then-run recipe, the `-t upload` behaviour and the SDL dummy-driver form, and the platform compatibility guide links to it.

* **microSD persistence for developers**: the persistence guide gained a save-slots-on-a-microSD section (the two build flags, `SdConfig`, `init()` argument rules, the CYD pin table, separating the panel and card SPI buses, atomicity, removable media and the FATFS cost) and the flag is in the configuration table, the API/guide indexes and the platform-compatibility adapter list. `docs/api/persistence.md` documents `SdSlotStore` and `SdConfig`; `ISlotStore` states the one exception FAT forces on replace-or-keep (a power loss between remove and rename can leave the slot empty); the roadmap, examples catalogue and testing docs list the adapter, its `esp32sd` environment and its board smoke; and the generated API pages include both new headers.

# 1.15.0

A minor release: isometric rooms. `gameplay::buildRoomGraph(layer, graph, proj, perRoom)` builds a room graph for a projected scene, with each room's camera rect taken from its cells' diamonds and optionally widened by the art its own map draws, and `gameplay::roomProjection(proj, room)` places a per-room map with local cells where the room sits in the scene. This is the API the Tilemap Editor's one-map-per-room isometric export targets. It also fixes two 2bpp defects: `computeSpanTable(Sprite2bpp&)` now reads the blit's bit order, and the 2bpp blit no longer reads past the sprite data. The 1bpp bit order is documented as the renderer draws it. The orthogonal room API and every existing draw are unchanged.

### Added

* **Rooms under a projection (`PIXELROOT32_ENABLE_GAMEPLAY_ROOM` + `PIXELROOT32_ENABLE_TILEMAP_PROJECTION`)**: `gameplay::buildRoomGraph(layer, graph, proj, perRoom = nullptr)` builds a `RoomGraph<N>` for an isometric (or any projected) scene. Each room's camera rect is the screen box of its cells' diamonds: the four corners of `[originCol, originCol + cols] × [originRow, originRow + rows]` through `cellToScreenX/Y` (each a cell's centre, where tiles anchor), moved half a cell by `-(axisX + axisY) / 2` and rounded outward for an odd basis, so a floor-only room's rect is exactly the floor art it draws; widened by an optional per-room `graphics::ScreenBounds` (typically `expandProjectedMapBounds` over the room's own map) for art that overhangs its cells. `gameplay::roomProjection(proj, room)` is a `constexpr` helper that moves the projection's origin to the room's origin cell, so a map holding one room with local cells from `(0, 0)` draws where the room sits in the scene. Validation keeps the orthogonal shape and fails closed for the whole layer, adding a degenerate projection (`projectionDet < 1`) as a reason; `kMaxRoomWorldCoord` applies to the projected, widened box on both sides (`[-32767, 32767]`), since negative screen X is normal under an isometric basis and `Room`/`Camera2D` already store and clamp signed bounds. `RoomData`/`RoomLayer` are unchanged: rooms stay in scene cells and `tileWidth`/`tileHeight` are the cell stride (32×16 for 2:1 isometric). The orthogonal `buildRoomGraph(layer, graph)` is unchanged in behaviour; both overloads now share one add-and-wire pass.

### Fixed

* **1bpp `Sprite` bit order documented as the renderer draws it**: the `Sprite` struct and `Renderer::drawSprite(const Sprite&, ...)` docs (and the generated `Sprite` API page and the graphics guidelines) said bit 0 is the leftmost pixel, while every 1bpp blit (`drawSprite`, the scaled overload, `drawMultiSprite`, fonts and 1bpp tilemaps, orthogonal and projected) has always drawn bit `(width - 1)` as the leftmost pixel and bit 0 as the rightmost. The docs now state the renderer's order; no code changes, so existing 1bpp sprites draw as before.

* **`computeSpanTable(Sprite2bpp&)` reads pixels in the 2bpp blit's bit order**: it read each byte MSB-first (pixel `col` at shift `(3 - (col & 3)) * 2`), while `Renderer::drawSpriteInternal(Sprite2bpp)` reads LSB-first (the compiler's `pack_2bpp` layout, pixel `col` at byte `col >> 2`, shift `(col & 3) * 2`). The computed `rowMinX`/`rowMaxX` therefore clipped opaque pixels at the row edges. The row stride already matched. The 4bpp overload was correct and is unchanged.

* **The 2bpp sprite blit no longer reads past the sprite data**: `Renderer::drawSpriteInternal(Sprite2bpp)`, which also draws 2bpp tilemaps (orthogonal and projected), read each row as 16-bit words through a `reinterpret_cast` over the byte-granular row stride `(width * 2 + 7) / 8`. For widths with `width % 8` in 1..4 the last row's final word reached one byte past the sprite data, and rows of an odd stride started at odd addresses (unaligned 16-bit loads, undefined behaviour and risky on Xtensa). The blit now reads byte by byte through `PIXELROOT32_READ_BYTE_P` (pixel `col` at byte `col >> 2`, shift `(col & 3) * 2`, one fetch per 4 pixels); the pixels drawn are unchanged, with and without `flipX`.

### Documentation

* **Tilemap Editor docs describe the completed isometric export** (`docs/tools/tilemap-editor/`): the zero-extent slot 0, the depth-guard split with `extern` `TILESET_SPRITES` and `inline constexpr` constants, `TILESET_MAX_TILE_HEIGHT`, precomputed span tables (4bpp and 2bpp), the **Install palette in init()** option (`None` / `Background` / `Dual`), the three `static_assert`s, the 1bpp width limit and bit order, one map per room (`ROOM_LAYERS[]`, `NUM_ROOM_LAYERS`, `LAYERS_PER_ROOM`, `ROOM_LAYER` in cell stride) drawn through `ISO_PROJECTION` or `roomProjection()`, and the re-export cycle. [Projected Tilemap: Producer Obligations](docs/architecture/projected-tilemap-producer-obligations.md) now reads the `iso_dungeon` demo's editor-produced export as its reference.

# 1.14.1

A patch release with no engine API change: the engine now requires PixelRoot32-APU `^2.3.0`, its documentation describes the `Legacy` / `Nes` / `Famicom` profiles, and the `apu_profiles` example plays its complex piece in time.

### Changed

* **PixelRoot32-APU dependency raised to `^2.3.0`** (`library.json` and the `native_test` environment): the engine now builds against the APU release that ships the `Famicom` profile, the NES drum period policy and `INSTR_KICK_TRI`.

* **`SoundProfile::Famicom` replaces `Hybrid` (behaviour change for profile value 2)**: `Famicom` is value 2, so a stored `2` keeps working, and `SoundProfile::Hybrid` remains a `[[deprecated]]` alias of it, so existing code compiles with a warning. It has the `Nes` character (linear default envelope, ideal SAW ramp, stepped NES duty, unipolar noise, NES-weighted mix) and differs from `Nes` only in the output stage: HPF 37 Hz → LPF `min(14 kHz, 0.45·fs)` with a −0.27 dB trim, against `Nes`'s HPF 90 Hz → HPF 440 Hz → LPF and +1.10 dB, so bass and kick fundamentals survive. Content tuned for the old `Hybrid` should be re-checked by ear: decays are linear instead of exponential, SAW is no longer band-limited, the low end is louder relative to the rest and the master level is lower (canonical-track peak about 20 % of full scale instead of 41 %). A note can still request `EnvelopeCurve::Exponential`. The audio API, guide and architecture pages and the generated `apu` API reference describe the three profiles as `Legacy` / `Nes` / `Famicom`.

* **`examples/apu_profiles` plays `Famicom`**, and its complex piece is now a four-track transcription of the Tool Suite sample "Crystal Cascade" (150 BPM): every timed voice is a sequencer track of the same 64-step length, replacing the `millis()`-driven SFX layer that drifted against the music.

### Added

* **Drum presets for the NES profiles, from APU 2.3.0**: under `Nes` and `Famicom`, `INSTR_KICK` and `INSTR_SNARE` keep their authored noise period (60 and 15 samples) instead of collapsing to the 1-sample hiss of NES period LUT index 0, while `INSTR_HIHAT` takes index 0, the bright NES hi-hat; `Legacy` is unchanged. New `INSTR_KICK_TRI`, a triangle kick for a TRIANGLE track that glides from 196 Hz to 50 Hz in 45 ms.

# 1.14.0

### Added

* **Persistence module (`PIXELROOT32_ENABLE_PERSISTENCE`, default `0`)**: optional save data for settings, scores and small save slots, built as storage models separated from media so a new medium adds an adapter without touching the interfaces or game code. `IKeyValueStore` holds named `int32_t`/`uint32_t`/blob values (one value per key, last write wins, explicit `commit()`); `ISlotStore` holds a fixed number of numbered records with replace-or-keep writes. Every call returns a typed `StoreResult` (`Ok`, `NotFound`, `TooLarge`, `NoSpace`, `Corrupt`, `IoError`, `Unavailable`, `InvalidKey`, `InvalidArgument`), every read takes a capacity and never writes past it, and keys follow one rule on every medium (1..15 bytes of `[A-Za-z0-9_-]`). `RecordCodec` wraps a payload in a 16-byte little-endian envelope (magic `PRST`, envelope version, game-owned schema version, length, CRC-32 over the header and payload) and reports the schema version without judging it. `PersistenceService` binds a settings store and a saves store, never returns null (an unbound role answers `Unavailable`) and adds `saveRecord`/`loadRecord` (slots) and `saveSettingRecord`/`loadSettingRecord` (settings keys) over caller-owned scratch buffers; it never commits on its own. Adapters: `Esp32NvsKeyValueStore`/`Esp32NvsSlotStore` over ESP-IDF NVS (never erases the partition, byte-compatible with Arduino `Preferences` blobs), `HostFileKeyValueStore`/`HostFileSlotStore` for native builds (one file per record, temp file plus replace-existing move), and `MemoryKeyValueStore`/`MemorySlotStore` with fault-injection hooks for tests. One adapter contract suite runs on the host (memory and host files, `native_test_persistence` CI step) and on the board through `tools/persist_nvs_smoke`, which also checks `Preferences` compatibility and measures write cost (on the CYD a `setBlob` takes about 4 ms on average and up to about 13 ms, stalling flash-resident code on both cores, so games save at safe points; `commit()` takes about 12 us). The smoke tool's `keep_nvs.py` drops the `boot_app0.bin` image the Arduino build flashes at `0xE000`, which erases NVS data in custom partition tables whose `nvs` covers that address. Static RAM on the ESP32: 16 B for the service, 24 B per NVS key-value store. Ships with architecture, guide and API documentation. Existing builds are unchanged: the flag defaults to `0` and contributes no symbols or Engine bytes.

* **Audio render block raised to 512/1024 (`AudioConfig::blockSize` is now the render unit)**: the block is the unit the backends derive their buffering from, and the defaults move from 256 (FPU) / 128 (no FPU) to 512 / 1024 -- the depth that yields 23.2 ms of latency on the dual-core ESP32 and 46.4 ms on a single-core part at 22 050 Hz. `AudioEngine::getBlockSize()` exposes the configured block; the I2S, DAC and native backends validate it in `init()` (a positive multiple of 128, at most `PR32_AUDIO_MAX_BLOCK_SAMPLES` = 1024) and size their ring from it -- `dma_buf_len = 128`, `dma_buf_count = clamp(blockSize / 128, 2, 8)` -- instead of hard-coding a depth, and the render buffer is a member of that size rather than a stack array. The block is also the command granularity, so a queued command may be applied up to one block later than it was submitted: that is the trade for the lower wake-up rate, and the reason the defaults moved. Underruns are counted instead of guessed (`getUnderrunCount()`, `getWorstRenderUs()`), `tools/apu_underrun_probe` is the on-board gate each board runs at its own block size, and `docs/guide/audio.md` carries the block/latency/underrun table. Existing sketches keep compiling; a block a backend rejects logs an error instead of rendering a wrong-sized buffer.

* **Caller-supplied 8bpp expansion table (`DrawSurface::setPalette8`)**: an 8bpp surface always expanded its bytes with the driver's own `color8to16()`, i.e. RGB332, so a scene whose bytes are palette indices rather than colours lost most of its blue channel and had every near-neutral entry tinted -- the engine, not the scene, decided how the frame looked. `DrawSurface::setPalette8(const uint16_t* lut565)` takes 256 entries of RGB565 in the engine's colour convention, and `nullptr` restores the default expansion; the base implementation is a no-op, so no other surface is forced to implement it and a driver with no 8-bit buffer ignores the call. `TFT_eSPI_Drawer` overrides it in both of its present formats: the RGB565 path stores each entry byte-swapped (the form `pushPixelsDMA()` dumps) and the RGB444 path packs the same entry through `packRgb565ToRgb444()` and rebuilds the duplicated-pixel pair LUT, so the 1:1, 2x and scaled paths all present the caller's colour from one call site. The table already existed -- `paletteLUT`, the 256-entry array `buildScaleLUTs()` filled from `color8to16()` -- so this costs no RAM and adds no per-frame work: the present is the same lookup it was. Only the present path reads the table; `drawTileDirect()` and the sprite primitives store bytes and never consult it, so the table is exactly the presentation mapping. Pinned by `test/unit/test_rgb444/`, which asserts the two transforms the table builder applies to a supplied entry.

* **`PIXELROOT32_DRAIN_PRESENT`**: the deferred tail normally survives into the next frame so its SPI time overlaps that frame's update and draw work, which only holds while the tail is short relative to the frame. A configuration whose present time approaches the frame budget leaves a transfer in flight while the surface is being rewritten, which shows up on the panel as torn scanlines. The new flag closes the transfer at the end of present instead. It is undefined by default, so every existing build keeps the overlap, and when it is defined the cost is bounded by one block of the present path and the software no longer depends on the tail having finished.

### 🐛 Fixed

* **Native shutdown no longer depends on the destruction order of the process globals (issue #273)**: `SDL2_Drawer`'s destructor called `SDL_Quit()`, which tore down the whole SDL library -- including the audio subsystem `SDL2_AudioBackend` had initialised and the device it still had open. `Engine` owns the drawer and the application owns the backend, so the documented `platforms/native.h` pattern (backend declared before the `Engine`, therefore destroyed after it) freed the SDL state the backend closed afterwards: roughly 40% of window closes on Windows aborted with `0xC0000005` (`3221225477`) while static storage was being destroyed, and any `--target exec` CI job flaked about four times in ten. Each native driver now owns exactly the subsystem it initialised: `SDL2_Drawer::init()` acquires `SDL_INIT_VIDEO` (checked, and logged on failure) and its destructor releases only that flag, while `SDL2_AudioBackend` acquires `SDL_INIT_AUDIO`, closes its device and quits that subsystem, skipping the close when `SDL_WasInit(SDL_INIT_AUDIO)` is already false. Neither destructor calls `SDL_Quit()`, so a documented ordering change is not required and no public API, header signature or build flag moves; the process exit reclaims the library, and a native application that initialises other SDL subsystems for its own use (game controller, joystick) no longer has them killed by the engine. Observable behaviour change: `SDL_Quit()` does not run at engine teardown, so SDL's own global bookkeeping is released at process exit instead. Pinned by `test/test_native_sdl_teardown/` in the new `native_test_sdl_teardown` environment, which selects SDL's dummy video and audio drivers and asserts both orders (engine first, then backend, and backend first, then drawer); the suite failed on both assertions before the change and is wired into CI as its own step. The residual window -- the SDL audio callback can still run between `~Engine` and `~SDL2_AudioBackend`, because the device belongs to an application-owned backend -- is documented in `docs/architecture/layer-drivers.md` and is the argument for a single owner that closes the device before the audio engine dies.

# 1.13.0

### Added

* **ESP-NOW networking module (`PIXELROOT32_ENABLE_NETWORKING`, default `0`)**: an optional router-free peer-to-peer layer. `NetSession` provides broadcast HELLO/BYE discovery, a fixed peer table, per-message reliable delivery (ACK, bounded retry, a 64-bit duplicate window with serial arithmetic and duplicate re-ACK) and a Scene event hook drained by `Engine::update()`. `NetTransport` has two backends: `ESP32EspNowTransport` for real ESP-NOW (station without an access point, atomic SPSC staging rings) and `LoopbackTransport` for deterministic native tests with injectable loss, duplication, reordering, delay and send-busy. `NetCounter` is the reference convergent shared value: idempotent operations, snapshot-based reboot resync with an explicit snapshot request, and `isResyncing`/`isOutOfSync` for the game. Ships with three examples: `examples/esp_now` (shared counter), `examples/esp_now_dice` (commit/reveal prototype) and `examples/esp_now_ping` (tagged custom messages), plus a `native_test_networking` CI environment and architecture, guide and API documentation. The ESP-NOW backend compiles against Arduino-ESP32 2.0.x and 3.x. Existing builds are unchanged: the flag defaults to `0` and contributes no symbols or Engine bytes. v1 has no encryption or authentication (LMK is planned for v2), so the link is only as private as the radio's coverage.

# 1.12.0

### ✨ Added

* **Multi-color speaker portraits (`DialogLine::portrait2bpp`/`portrait4bpp`, `DialogBoxStyle::portraitsEnabled`)**: a line can now carry a 2bpp (4-color) or 4bpp (16-color) flash face alongside the existing 1bpp `portrait`, drawn 1:1 at the same content-top position and resolved through the line's new `portraitPaletteSlot` (0..7) instead of `portraitInk`, so speakers get higher-detail faces than 1bpp allows. Requires `PIXELROOT32_ENABLE_2BPP_SPRITES`/`PIXELROOT32_ENABLE_4BPP_SPRITES` (the blit of a compiled-out format is a no-op, and DialogBox reads such a portrait as absent, keeping layout and draw in agreement). When several portrait pointers are set, 4bpp wins, then 2bpp, then 1bpp -- one priority shared by layout and draw, so measured and drawn portraits cannot disagree. `portraitsEnabled` (default true) turns portraits off globally with portrait-less geometry bit for bit, so dialogs work without portraits without touching scripts; all three pointers null already did the same per line. Portrait sizes are a closed set (`DialogPortraitSize::Size16/24/32`, declared per style in `portraitSize`, default 16): faces are authored at the box size and anything larger is ignored rather than drawn, so no portrait can overflow the panel (there is no 2bpp/4bpp scaler or clip rect). The runner never reads the new fields. `DialogLine` grows 24 → 36 B ESP32 / 40 → 64 B native (two pointers + slot); `DialogBoxStyle`/`DialogBox` unchanged (switch + box fit existing tail slack). Pinned by 13 new `test_dialog_box` tests (2bpp slot, 4bpp slot, priority, disabled switch, tall-4bpp measure, real-Renderer framebuffer pixels, box values/default/over-box tall/over-box wide/bigger-box, caret-past-left-portrait, caret-with-right-portrait) and demonstrated in `examples/dialog` (4bpp Dragon Quest-style slime + green-cap hero; the example enables both sprite flags).
* **Speaker portraits (`DialogLine::portrait`, `PIXELROOT32_ENABLE_DIALOG`)**: an optional flash-resident 1bpp `graphics::Sprite` per line, drawn 1:1 at the top of the panel's content area in `DialogBoxStyle::portraitInk` (default White) — top-left by default, top-right with the new `kLineFlagPortraitRight` (`0x02`) flag, so two speakers face each other across alternating lines. The text column (speaker, body, choices) shifts to the other side and the body wrap narrows by portrait width + one padding; a null portrait reproduces portrait-less geometry bit for bit. `measureHeightPx()`/`pageCountFor()` size and wrap for the narrowed column and take the taller of portrait and text block per line. The runner never reads either addition (the flag is covered by its mask-and-ignore rule, pinned by a new runner test); `choiceRect()` still reports the full content-width row. The pointer sits last in `DialogLine` with a `nullptr` default, so existing 9-value initializers keep compiling; only the forward declaration `graphics::Sprite` crosses the gameplay/graphics boundary, keeping the runner headless. `DialogLine` grows 20 → 24 B ESP32 / 32 → 40 B native; style +1 B absorbed on both targets, `DialogBox` unchanged. Pinned by 6 new `test_dialog_box` portrait tests (+ flag value + runner indifference) and demonstrated in `examples/dialog` (Narrator right, Guide left). Third post-MVP dialog item from the roadmap.
* **Multi-column dialog option rows (`DialogChoice::detail`, `PIXELROOT32_ENABLE_DIALOG`)**: an optional second-column flash literal per choice (a price, a "once" tag), drawn right-aligned against the panel's inner edge on the same row baseline with per-column colour (`DialogBoxStyle::inkDetail`/`inkDetailSelected`, defaults Gray/Cyan; labels keep `ink`/`inkSelected`). Null (or empty) detail draws nothing, reproducing single-column geometry bit for bit; `DialogRunner` is untouched (the row is still one selectable unit, filter/confirm/indices unaffected), `choiceRect()` still reports the full row, and `measureHeightPx()` is unchanged (one row per choice). Neither column wraps and `drawText()` does not clip, so the game keeps `label + detail` within `contentWidth - caretGutterPx`; on overlap the detail draws second and wins visually. `DialogChoice` grows 8 → 12 B ESP32 / 16 → 24 B native (second pointer); `DialogBoxStyle` 24 → 28 B ESP32 (+0 native, slack absorbed), `DialogBox` 28 → 32 B ESP32 (+0 native). Pinned by 5 new `test_dialog_box` multi-column tests and demonstrated in `examples/dialog` ("Ask a riddle" shows "once"). Second post-MVP dialog item from the roadmap.
* **Conditional dialog options (`ChoiceFilterFn`, `PIXELROOT32_ENABLE_DIALOG`)**: a game-supplied `gameplay::ChoiceFilterFn` visibility predicate bound via `DialogRunner::setChoiceFilter(owner, filter)` hides options the game state disqualifies (a "Buy" line the player can no longer afford, a one-time riddle). The runner evaluates it lazily on every `choiceCount()`/`choice()`/`select()` query and every `ShowingChoices` `feed()`, so the visible set always reflects live state with no explicit invalidation; reported indices are compacted over the visible choices, `Confirm` emits the visible index with the underlying choice's `tag`/`next`, and a fully-hidden line behaves exactly like a zero-usable-choices line. `refreshChoices()` renormalizes the selection after filter-relevant state changes (bumping `revision()` only on a real move) for presenters polling `needsRedraw()`; `DialogBox` inherits the filtering through `runner.choiceCount()`/`choice()` with no changes, and `measureHeightPx()` keeps sizing for the unfiltered maximum so a pre-sized panel always fits. The filter must be pure (no calls back into the runner); a reentrant call fails open instead of recursing. Null by default: zero behaviour change without it. `DialogRunner` grows 8 B (two pointers) plus one flag byte sharing the new padding: 28 → 36 B ESP32, 40 → 56 B native; `DialogChoice`/`DialogLine` layouts untouched. Pinned by new `test_gameplay_dialog_runner` filter tests and demonstrated in `examples/dialog` (the riddle hides once asked). First post-MVP dialog item from the roadmap.
* **Static segment collision shape (`CollisionShape::SEGMENT`)**: `PhysicsActor::setSegment(a, b)` turns a (usually static) actor into a line-segment wall at any angle — diagonal cushions, ramps, cut corners; one segment per actor, so a polyline table is N static segment actors. Endpoints are offsets from `position` and width/height sync to the bounding box, so `getHitBox()` and the broadphase work unchanged. Circle-vs-segment contacts flow through the existing impulse/restitution path: the normal is perpendicular to the segment for interior hits and radial at the end points (which behave as zero-radius circles, so bodies cannot slip through a shared corner joint). Segment-vs-segment pairs produce no contact. API shape taken from the validated Lunar Pool demo's cushion physics (`games/pool`); pinned by `test/unit/test_collision_segments/` (perpendicular hit, 45° wall, corner joint, zero-length segment, both registration orders). Closes #241.
* **AABB-vs-segment collision (`CollisionShape::SEGMENT` × `AABB`)**: boxes no longer fall through segments — the crates on the `examples/physics` ramp now rest and bounce while the balls keep bouncing. `CollisionSystem::generateAABBVsSegmentContact()` takes the closest point on the segment to the box center (same projection-with-`[0,1]`-clamp as circle-vs-segment, so interior hits give the perpendicular ramp normal and clamped endpoints give the radial corner normal), clamps it to the box (inside/on-edge means overlap or exact touch; any positive gap means no contact, since the segment has no radius), and reuses the circle-vs-segment normal logic pointing from the segment toward the box. Penetration is the distance to the nearest box face, which expels an axis-aligned rest exactly and converges for ramps over successive frames. `checkCollision()` already answered this pair via `intersects(Segment, Rect)` and is now pinned by tests. Covered by `test/unit/test_collision_segments/` (contact, separated, perpendicular reflection both registration orders, 45° reflection, degenerate point, `checkCollision` both directions). Follows up #241.
* **Configurable penetration correction (`PHYSICS_BIAS`, default `0.2f`; `PHYSICS_SLOP`, default `0.02f`)**: each step now corrects `(penetration - SLOP) * BIAS`, tunable per game from `platformio.ini` instead of editing engine headers. Closes #245.
* **Rest threshold (`PHYSICS_REST_THRESHOLD`, default `0.0f` = off) plus at-rest queries**: with the threshold set, `RigidActor::integrate()` snaps a slow body with no game-applied force to exactly zero velocity instead of creeping asymptotically under proportional friction; gravity injected by `integrate()` itself does not block the snap, and the branch compiles out at the default `0`, preserving existing behavior. `PhysicsActor::isAtRest()` and `CollisionSystem::allBodiesAtRest()` let turn-based games (pool, golf, artillery) detect a stopped table without iterating their own entities. Covered both ways by `test/unit/test_physics_rest/`: the default build pins unchanged behavior, the `native_test_physics_rest` env (+ CI step) pins the snap. Closes #246.
* **Broadphase/narrowphase capacity reporting**: debug builds now count silently dropped entities, contacts and per-body candidates instead of losing them without a trace, and `PHYSICS_MAX_CANDIDATES_PER_BODY` (default `64`) bounds narrow-phase work per body. Pinned by `test/unit/test_physics_limits/`. Closes #243.
* **`graphics::TransitionConfig` through `Engine::triggerTransition()`**: wipe direction (all four `WipeDirection` values), DiagonalWipe sub-step and per-phase iris centers in one call; existing overloads forward to it with defaults, so a transition never inherits a previous call's direction. Pinned by ST-15–ST-18 in `test_scene_transition`. Closes #240.

### 🔧 Changed

* **Physics docs no longer overstate determinism**: the fixed timestep is now documented as deterministic *per build*, not across hardware (`Scalar` is `float` on ESP32 and native). Closes #244.

### 🗑️ Removed

* **Dead `VELOCITY_DAMPING` / `MAX_VELOCITY` / `MIN_VELOCITY`**: settable via `-D` but never read by any code; removed from headers, sources, docs and in-repo `platformio.ini` files. **Migration:** builds that define them still compile (a stray `-D` is harmless), but the macros do nothing — delete them. `Demo-Projects` games `brick_breaker`/`pong` still set the removed flags (noted on the PR). Closes #242.

# 1.11.0

### ✨ Added

* **`graphics/TextLayout`**: `wrap()`/`measureWidthPx()`/`countWrappedLines()` give games glyph-accurate word wrap and measurement over `FontManager`, replacing per-game ad hoc metrics (Chess's `kFontAdvance=6`, Top Down City's hand-counted `kShopFooterChars=19`). Stateless and allocation-free: `wrap()` writes into a caller-supplied `WrappedLine outLines[]` span, capped at `maxOutLines`, and never allocates. Every slice is a `std::string_view` BYTE range into the caller's own buffer; every measurement and index is in GLYPHS, one cell per `FontManager::nextGlyph` step, never one per byte, so a multi-byte UTF-8 string has `byteLength > glyphCount`. `measureWidthPx()` is a thin forward to `FontManager::textWidth`, so it can never disagree with what `Renderer::drawText` actually draws. `wrap()` accepts a `skipLines` parameter computed within the same single wrap pass, so a presenter can render page N (`skipLines = page * linesPerPage`) with no second wrap and no heap. `countWrappedLines()` returns the total wrapped-line count for a page count without wrapping twice. A remainder made only of spaces opens no wrapped line: a break consumes exactly one space, so N trailing spaces would otherwise leave N-1 to start a fresh scan, and that scan emitted an invisible line which still cost a line slot, vertical space and part of a presenter's paging budget -- in a `DialogBox` capped at `DialogMaxWrappedLines` rows it could force a page holding nothing but the next-page cue. `wrap()` and `countWrappedLines()` agree on this, so a presenter that measures before wrapping cannot see a different count than it later renders; a newline still in the remainder is real content and still opens its deliberate blank line. Unflagged -- it depends only on `FontManager`, and `graphics/DialogBox` is its only caller inside the engine. A characterization test in `test/unit/test_text_layout/` pins `FontManager::nextGlyph`'s existing behaviour for a malformed 3-/4-byte UTF-8 lead sequence (it consumes its whole declared sequence length unconditionally, silently swallowing any plain-ASCII bytes that follow) without changing it -- `nextGlyph` never advances past the end of its input and never fails to progress, so this stays memory-safe and terminating; fixing `nextGlyph`'s continuation-byte validation for those lead widths remains out of scope for this change.
* **`gameplay/DialogTypes` (`PIXELROOT32_ENABLE_DIALOG`, default `0`)**: the flat data model the headless dialog runner runs on -- `DialogLine`, `DialogChoice`, `DialogScript`, `LineKind`, `DialogState`, `DialogAction`, `DialogEventType` and `DialogEvent`, plus the `kNoLine`/`kNoChoice` sentinels and `kLineFlagAllowCancel`. Ships complete in the same release, so no enumerator is added once a game is already switching on these enums. `EngineConfig.h` gains `DialogMaxChoices=4` and `DialogMaxWrappedLines=4`. Zero bytes reserved with the flag off: every symbol lives behind the guard, proven by `test/unit/test_dialog_types/`'s `#else TEST_PASS_MESSAGE` stub. With the flag on, the same file also pins `DialogChoice`/`DialogLine` `sizeof` on both ESP32 (4-byte pointer) and 64-bit native (8-byte pointer), and `DialogScript`'s ESP32 flash-budget figure, as regression guards against silent layout drift. Every symbol here is consumed by `DialogRunner` and `DialogBox`: `DialogLine::flags` gates `Cancel` through `kLineFlagAllowCancel`, `DialogChoice` and `LineKind::Choice` drive `DialogState::ShowingChoices`, and `DialogEventType::{ChoiceConfirmed,Cancelled}` are two of the four events the runner emits, alongside `LineEnter` and `Ended`.
* **`gameplay/DialogRunner` (`PIXELROOT32_ENABLE_DIALOG`)**: the headless five-state dialog machine -- `Inactive`, `ShowingText`, `AwaitingAdvance`, `ShowingChoices`, `Finished` -- driven entirely by semantic `feed(DialogAction)`/`update(deltaTimeMs)` calls, with no `Renderer`, `InputManager` or `Font` dependency. `start()`/`enterLine()` picks `ShowingText` vs. `AwaitingAdvance` by whether the entered `DialogLine::autoAdvanceMs` is nonzero; `Confirm` aliases `Advance` in both. `LineEnter` fires unconditionally on every line, including a `tag` of 0. Follows `DialogLine::next` on `Advance`/auto-advance until `kNoLine` or `LineKind::End`, and clamps to `Finished` -- rather than indexing out of range -- when `next` is out of bounds. `setPageCount()` lets a presenter declare how many pages the current line's wrapped text occupies; the runner advances through them before following `next`, resets to one page on every line entry, clamps the current page when the count shrinks, and is a no-op -- including no `revision()` bump -- when there is no current line (`Inactive`/`Finished`), so an async text-wrap result landing a frame late can never look like a redraw-worthy change. `feed()` is total: any action illegal in the current state is a silent no-op -- no state change, no `revision()` bump, no event. A rejected `start()` (bad script or out-of-range `first`) fully resets the runner rather than leaving it pointing at whatever a prior successful `start()` left active, so `currentLineId()`/`currentLine()` correctly report "not on a line" instead of risking a stale-pointer read into a script the caller may have already freed. `stop()` fires no event, the same reasoning as `StateMachine::reset()`. `enterLine()` assigns `state()` before emitting `LineEnter`, so a `DialogEventFn` that reads the runner mid-callback always sees a value consistent with `currentLineId()` already pointing at the entering line; reentrant calls that same callback makes back into `feed()`/`update()`/`start()` are ignored rather than recursing, which is what keeps a cyclic `DialogLine::next` chain from overflowing the stack on ESP32 -- `stop()` remains legal to call from inside the callback, since it never emits and cannot recurse, and a callback that calls `stop()` while entering a `LineKind::End` line is respected rather than silently undone by the trailing transition that would otherwise finish the line a moment later. A reentrant `start()` call (made from inside the callback) also returns `false`, like a rejected script does, but with zero effect on the runner -- the outer call already in flight keeps its session; the two `false` outcomes are distinguishable only by the caller's own context, documented as a deliberate limit of a `bool` return rather than left implicit. `ShowingChoices` is now fully implemented, not entry-only: `choiceCount()`/`choice()`/`selectedChoice()`/`select()` round out the public surface, and `Up`/`Down` move the selection clamped at the boundaries (never wrapping, and bumping `revision()` only on an actual change), `Confirm` emits `ChoiceConfirmed` carrying the chosen `DialogChoice`'s own tag and then follows its `next` (`kNoLine` finishes the dialog, same as a text line), and `Cancel` is honored only when the line's `flags` carry `kLineFlagAllowCancel` -- tested through an explicit bitmask, never `flags` truthiness, so an unrelated reserved bit can never be misread as permission and a known bit alongside an unknown one still works. `Advance`/`None` stay no-ops in this state, and `Up`/`Down`/`Confirm` are no-ops on a line with zero usable choices. `Cancel` never leaves the line: an honored `Cancel` only emits `Cancelled`, on a line with zero usable choices too, so a game that wants it to close the dialog calls `stop()`, which is legal from inside the callback. `choiceCount()` clamps a line's declared count to `config::DialogMaxChoices`, to what `DialogScript::choices` actually holds from `firstChoice`, and to the `kNoChoice` (`0xFF`) sentinel: `ChoiceId` is a `uint8_t` while `DialogScript::choiceCount` is a `uint16_t`, so a script may carry more than 255 choices overall, but no single line may address one at or past index 255 -- doing so now clamps to zero usable choices rather than exposing an index a caller cannot distinguish from "no choice" or reading out of bounds. `Confirm`'s `ChoiceConfirmed` emission is a second event dispatch with a trailing state transition after it (alongside `enterLine()`'s existing trailing `finish()`); a callback that calls `stop()` from inside it is respected the same way, gated on the runner still being on the same line the choice was confirmed on. `stop()` no longer bumps `revision()` on an already-`Inactive` runner, matching the guard `start()`'s failure path and `setPageCount()` already had. Adds no field: `selected_` already existed for exactly this reason, so `sizeof(DialogRunner)` and its `static_assert` are unchanged. Zero heap allocation across a full session, proven by an instrumented `operator new`/`delete` across `start`/paging/advance/auto-advance/`stop`. `sizeof(DialogRunner)` is pinned at 28 B on ESP32 / 40 B on 64-bit native by a compile-time and a runtime guard in `test/unit/test_gameplay_dialog_runner/`, under a separate header `static_assert` that bounds it at `3 * sizeof(void*) + 16` so a config change that grows it fails the build.
* **`graphics/DialogBox` (`PIXELROOT32_ENABLE_DIALOG`)**: an optional default panel that renders a `DialogRunner` -- background, border, an optional speaker label, the current line's wrapped body text, and a single-column option list. The selected option carries two independent signals, not one: it is drawn in `inkSelected`, and a caret glyph (`DialogBoxStyle::choiceCaret`, `'>'` by default, `0` to disable) is drawn beside it. The caret is deliberately drawn in `ink` rather than `inkSelected`, because it exists to survive a palette that zeroes the `inkSelected` slot -- a game shipped a sprite palette with an empty Yellow slot and its selected choice rendered black-on-black, invisible; a caret sharing that slot would have vanished with it, while `ink` is the slot the body text already proves is visible. The caret reserves a gutter as wide as `{caret, ' '}` at the style's font and size, and choice text starts after it; the row rect `choiceRect()` reports still spans the gutter, so the whole row stays tappable. Choice text is not wrapped, so the gutter narrows the room an option's label has. Deliberately not a `UIElement`: both bundled demos build with the UI system off, and this keeps the dialog path independent of it. `draw()` is a template on the renderer type rather than taking a `Renderer&`, because `Renderer` declares no virtual methods -- a same-named method on a derived mock hides the base overload instead of overriding it, so a non-template parameter would statically bind to `Renderer`'s own drawing calls and never reach a test double, making the box unassertable; `MockRenderer` gains a matching 6-arg `drawText(..., const Font*)` capture so both call shapes resolve. Every pixel `draw()` and `choiceRect()` (touch hit-testing) use comes from one function, `computeLayout()`, so hit-test geometry and drawn geometry cannot drift apart from each other; `measureHeightPx()` (panel sizing without an active runner) has no runner to build a layout from, so it shares `computeLayout()`'s row-height formulas instead, the same reasoning applied one level down. `draw()` is the only place that calls the runner's `setPageCount()`, since only this class can wrap the current line's text and therefore only it can know how many pages that text needs; the runner itself has no `Font` and no panel width to derive that count on its own. Paging renders one page at a time via `TextLayout::wrap`'s `skipLines` parameter, so a multi-page line never wraps twice. Zero heap allocation in every method, and zero bytes reserved with the flag off.
* **`examples/dialog`**: a self-contained PlatformIO project (`native`, `esp32dev`) exercising `DialogRunner` and `DialogBox` end to end -- a line that auto-advances on its own timer, a 3-line linear chain the player advances by hand, and a 3-option `Choice` line whose branches rejoin at one ending. The scene only translates button presses into `DialogAction` values and reacts to `ChoiceConfirmed`; it turns on `PIXELROOT32_ENABLE_DIALOG=1` and nothing else, so every other build flag stays at the engine's default.
* **Accented Latin Characters (`PIXELROOT32_ENABLE_FONT_LATIN1`, default `0`)**: the text pipeline can render `á é í ó ú ü ñ Á É Í Ó Ú Ü Ñ ¿ ¡ « » º`, so a game can ship Spanish text instead of approximating it. Source files stay UTF-8 — `"mañana"` is written and read as `"mañana"` in every editor and diff — and `FontManager` folds the `0xC2`/`0xC3` lead-byte pairs into codepoints `0xA0`-`0xFF` at draw time. Nothing wider is decoded, because `Font` indexes glyphs by a single byte and cannot address a higher codepoint at all; supporting CJK or Cyrillic would mean changing the `Font` format itself, not adding glyphs. A single-byte execution charset (`-fexec-charset`) was rejected despite being cheaper at runtime: correctness would have depended on a compiler flag living in each *game's* `platformio.ini`, and a game omitting it renders UTF-8 bytes against a Latin-1 table — silently wrong glyphs rather than a visible blank.
* **`Font` gains an optional supplement block**: `extGlyphs`, `extFirstChar`, `extLastChar` and `extYOffset`, **appended** to the struct so every existing 7-value aggregate initializer keeps compiling and value-initializes the new members to the disabled state. `FONT_5X7` declares the block; a custom font that does not is unaffected.
* **`FontManager::isCodepointSupported`**: the codepoint-aware companion to `isCharSupported`, which stays byte-scoped and unchanged. Deliberately a new name rather than an overload — existing call sites pass `int` literals, and an overload would have made those calls ambiguous and broken the build.
* **`scripts/generate_font5x7_latin1.py`**: generates the 96-entry supplement table from a declarative list of codepoints, so the block can grow without hand-aligning parallel arrays. The 77 undrawn codepoints share **one** zero array rather than carrying 77 copies of it. Idempotent — a second run reports `UP TO DATE` and leaves the tree byte-identical.

### 🔧 Changed

* **`FontManager::getGlyphIndex` returns `uint16_t` and reports "not found" as `FontManager::kNoGlyph` (`0xFFFF`) instead of `255`.** The old sentinel was itself a legal glyph index. A `Font` declaring `firstChar = 0, lastChar = 255` is valid today and yields a real index `255` for byte `0xFF`, which `Renderer::drawText` then read as "unsupported" and skipped — a glyph that silently refused to draw. No font shipped in this repository declares that range, so nothing rendered differently, but the collision capped any font at 95 glyphs and blocked accented-character support outright. **Migration:** a caller comparing the result against a literal `255`, or storing it in a `uint8_t`, must move to `kNoGlyph`. Neither breaks loudly — `0xFFFF == 255` evaluates false, so an unsupported character falls through the guard and indexes the glyph array out of bounds, and `uint8_t(0xFFFF)` truncates to `0xFF` and compares equal by accident. All six in-tree call sites are migrated. Three existing tests asserted `TEST_ASSERT_EQUAL_UINT8(255, index)` and would have stayed green while proving nothing for exactly that truncation reason; they now assert against `kNoGlyph` at full width. `test_font_manager` covers the widened contract, including a regression guard for the out-of-bounds read.
* **`textWidth` and `drawTextCentered` measure per glyph, not per byte.** Both previously advanced one cell for every byte, including bytes no font could render, so a UTF-8 accented string measured wider than it drew and centred text drifted left. They now consume the same decoder `drawText` uses, so measurement and drawing cannot disagree. **Nothing shipped in this repository moves** — there are no non-ASCII string literals in the engine or its demos, and every ASCII string measures and renders byte-identically, asserted by a golden-position test. A downstream game that already has an accented literal in its source **will** see `textWidth` and `drawTextCentered` change, in the direction of correctness.
* **Accented capitals render at the same baseline as unaccented ones.** At 5x7 the uppercase glyphs occupy all seven rows, leaving nowhere for a diacritic; widening the whole font to 5x8 would have shifted every existing string down one pixel. Instead the supplement glyphs are eight rows tall with the diacritic on row 0 and are drawn at `y + extYOffset` (`-1`), so the letter body lands on exactly the scanline an unaccented glyph would occupy. `Renderer::drawSprite` already clips per row, so text drawn at `y = 0` loses the accent row rather than reading out of bounds. This matters more than it sounds: the shipped demos render their interfaces in capitals, so accented capitals are the common case here, not the rare one.

# 1.10.1

### 🐛 Fixed

* **Display rotation 90/270 (landscape) was sheared with a black bar**: `DisplayConfig` now normalizes `DISPLAY_ROTATION` to 0-3 and, for 1/3 (90°/270°), swaps physical/logical dimensions and offsets before creating the `DrawSurface`. An ILI9341 panel configured as `PHYSICAL 240x320 + ROT=3` for landscape now creates a 320x240 sprite and DMA window instead of 240x320, removing the 80px black bar and shear seen in `games/top_down_city` on `esp32dev_ILI9341`. The swap is centralized in `DisplayConfig::applyRotationNormalization()`; `TFT_eSPI_Drawer::setRotation()` now only normalizes/forwards to `tft.setRotation()` to avoid double-swap. `U8G2` paths remain compatible (they match both `1` and `90` forms). No API change for orthogonal/square panels or `ROT=0/2`.

# 1.10.0

### ✨ Added

* **Cell-to-Screen Projection (`PIXELROOT32_ENABLE_PROJECTION`)**: `ProjectionSpec` describes where cell (0,0) lands on screen and how far one step along each cell axis moves — an origin plus a 2×2 integer basis. `cellToScreenX/Y` place a cell, `screenToCellX/Y` invert the mapping for touch picking. Orthogonal, isometric 2:1, isometric 1:1 and oblique layouts are all *values* of the one type, so isometric games stop hand-rolling diamond math without the engine gaining an isometric mode. Forward mapping never divides; the inverse floors toward negative infinity, so a touch one pixel outside the map lands in the cell outside it rather than being clamped into cell (0,0). A `constexpr ProjectionSpec` costs zero SRAM.
* **Projection-Agnostic Depth Keys (`PIXELROOT32_ENABLE_DEPTH_SORT`)**: `Entity::depthKey` plus `gameplay::compareByDepthKey` let a game state paint order directly instead of having it inferred from world Y. Ordering by `position.y + height` is correct only while screen depth tracks world Y — true for axis-aligned top-down games, false under any non-identity projection, where two cells can share a screen row at different world Ys. `compareByBottomY` is unchanged and stays the right choice for orthogonal games.
* **`GridMotion` under a projection**: `interpolatedWorld()` gains a `ProjectionSpec` overload, so an isometric actor reuses the same cell-to-cell stepping state an orthogonal one uses — including the property that one cell-axis step moves *both* screen axes.
* **Projection-Agnostic Static Layer Cache (`PIXELROOT32_ENABLE_STATIC_LAYER_SNAPSHOT`, default `0`)**: `graphics::StaticLayerSnapshot` caches static layers that **game code** draws, closing the gap `StaticTilemapLayerCache` cannot reach. That cache owns the `TileMap4bpp` it caches and redraws it when the cache goes cold, which presupposes a tilemap exists — an isometric or oblique floor has none in the default build, because `drawTileMap` assumes axis-aligned cells and cannot express a diamond unless given a projection (`PIXELROOT32_ENABLE_TILEMAP_PROJECTION`, default `0`). The snapshot inverts the relationship and never draws anything: the game calls `capture()` when the framebuffer holds its static layers and `restore()` afterwards, so what those layers are, and how they were drawn, is not the cache's business. With `PIXELROOT32_ENABLE_DIRTY_REGIONS` on, `restore()` repaints only the cells the previous frame's movers dirtied; without it, the whole buffer. Costs one logical framebuffer of heap per allocating scene (~57 KB at 240×240), which is why it defaults to off. Reference consumer: `examples/iso_dungeon`.
* **`DrawSurface::flushPendingTransfers()`**: settles a transfer a previous `present()` deliberately left in flight. Default no-op; `TFT_eSPI_Drawer` overrides it to call `waitForPendingDMA()`. `Engine` invokes it on exactly the frames a scene declines to redraw — without it, a scene reporting `shouldRedrawFramebuffer() == false` leaves the SPI write transaction open for as long as it stays still, locking out every other device on the bus.
* **Tile Foot Anchors (`TileMapGeneric<T>::tileFootY`, `footYFor()`)**: an optional per-tile table naming the pixel row within each tile's own sprite where its visual base sits — the anchor an isometric room needs to place a tile's *foot*, not its top-left corner, at a cell centre. `footYFor(index)` returns `tileFootY[index]` when a table is present and the index is in range, `0` otherwise (today's top-left behaviour), so a tilemap with no table is unaffected. The table is a `const uint8_t*` parallel to `tiles[]`, so declaring one costs one pointer on `TileMapGeneric` (`nullptr` by default) and no per-tile SRAM — the data itself lives in flash next to the tile art.
* **Projection-Aware Cell-Range Culling (`math::CellRange`, `math::cellRangeForScreenRect()`)**: `CellRange` is the half-open cell-space window `[startCol, endCol) x [startRow, endRow)` a screen rectangle covers under a given `ProjectionSpec`, found by inverting the rectangle's four corners through `screenToCellX/Y` instead of the four hardcoded orthogonal expressions `drawTileMap` uses today. Field names mirror `TilemapDirtyTrackingHelper`'s (`startCol`/`endCol`/`startRow`/`endRow`), so wiring it into the renderer is a rename-free assignment rather than a mapping. A degenerate projection or a non-positive rectangle returns an empty range, matching "nothing to draw".
* **Projected Tilemap Draw (`PIXELROOT32_ENABLE_TILEMAP_PROJECTION`, default `0`)**: a separate, wholly flag-guarded `Renderer::drawTileMap` overload for every tile format — `TileMap` (1bpp), `TileMap2bpp`, and `TileMap4bpp` — each taking a `const math::ProjectionSpec&` (a reference, not a pointer — there is no null form; the existing pointer-parameter overload of the same name is unaffected since this is unreleased) — the consumer for the two capabilities above. Backed by one shared `drawTileMapProjectedImpl<TileT>` so the projected geometry exists exactly once regardless of tile format; the per-format tail (which palette LUT to build, which blit to call) is selected with `if constexpr`. The plain orthogonal overloads are textually unchanged from before this feature existed. Each cell is placed through `cellToScreenX/Y` and anchored by `footYFor()` at `(centreX - tile.width / 2, centreY - footYFor(index))`, the same formula already shipped by hand in `examples/iso_dungeon/src/IsoDraw.h`; the cull window is padded by the tileset's largest sprite extent (one bounded scan over `tiles[]` per draw call, ~46 reads worst case against tilesets shipped in this repo); and dirty marking under a projection uses the sprite's own extent rather than the cell footprint, so a tile that overhangs its cell does not leave stale pixels behind. Requires `PIXELROOT32_ENABLE_PROJECTION=1` — building without it fails loudly with a named `#error` instead of a wall of missing-type errors. The 1bpp overload takes a single `Color` for the whole map: `Sprite::data` is one `uint16_t` per row, so `Sprite::width` is capped at 16 px — a 2:1 isometric diamond therefore caps at 16x8, and a solid-diamond floor renders as a flat monochrome region with no depth cue. An art constraint, not a defect. The projected path anchors from `TileMapGeneric<T>::tileFootY`, which the PixelRoot32 Tilemap Editor did not export when this entry was written; its isometric export now emits a `TILESET_FOOT_Y` table wired into `tileFootY`, so an editor-exported isometric map anchors each tile at its foot. Flash cost, measured on `esp32dev`/`examples/animated_tilemap` (a real `TileMap4bpp` consumer that calls only the plain, non-projected overload; clean builds, flags forced through `PLATFORMIO_BUILD_FLAGS`): flags off `325,840 B`, both flags on `325,808 B` — a **-32 B** move, unchanged by adding the 2bpp and 1bpp overloads, since a binary that never calls them strips their instantiations entirely just as it already stripped the 4bpp one (the flash cost tracks *use*, not just the flag). A prior measurement of this feature's 4bpp-only shape (before it was extracted into its own symbols, when the projected logic was an inline runtime branch inside the always-linked plain overload and therefore could not be stripped) found **+1,024 B** on the same vehicle; that number no longer applies to the shipped shape. Neither figure exercises the feature at runtime — no shipped example passed a non-null projection at the time this entry was written — so both measure "linked", not "executed". (An earlier draft of this entry cited `examples/iso_dungeon` and **+16 B**; that vehicle did not call `drawTileMap` at all at that time, so the figure measured incidental linker noise, not this feature. That is no longer the case — see the conversion entry below.)
* **`examples/iso_dungeon` converts `RoomRenderer::drawTiles` to the projected `drawTileMap` path.** The room's floor layer, previously 49 hand-rolled `drawSprite` calls, is now one `drawTileMap` call driven by a 7×7 tile-index grid and a 7-slot `TileMap4bpp` tileset. (That grid was originally baked at runtime from the room's char layout; it is now exported data — see the export-contract entry below, which supersedes the `RoomTileMap.h` this entry first named.) This is the first place in this repo where the projected path is *executed*, not merely linked — every flash figure above measures "linked". A differential test (`test/unit/test_iso_dungeon_projected_conversion/`) proves pixel-for-pixel identity against a frozen pre-conversion oracle for all three shipped rooms; no engine defect was found. See [Projected Tilemap: Producer Obligations](docs/architecture/projected-tilemap-producer-obligations.md) for what this conversion required of the tileset, and [Memory System](docs/architecture/memory-system.md) (Cell-to-screen projection section) for the executed-path measurement: `esp32dev` `firmware.bin` **+1,744 B**, SRAM **+80 B**. Not comparable to the `animated_tilemap` figures above — different vehicle, and that one still never executes the projected path.
* **`examples/iso_dungeon` is reshaped into the isometric Tilemap Editor export contract.** The room's tile layer moves from hand-authored code to **exported data** in the three-file shape the editor already emits for orthogonal maps (`assets/IsoDungeonRoomTileMap.h`, `.cpp` and `IsoDungeonRoomTileMapPalette.h`), so it can be read beside the real editor output in `examples/metroidvania` as the reference for what an isometric export must add. The runtime index bake is gone: a room's floor checkerboard, where the same `.` became `FLOOR_A` or `FLOOR_B` by `(x + y) & 1`, is now resolved once at export time into `ROOM0/1/2_INDICES`, because **a rule cannot be exported — only its result can**. Layout chars stay as the source of truth for gameplay (walkability, doors, prop placement); the differential test is what pins the two together, since its oracle still walks the chars and is compared against the exported map with a full-frame `memcmp`. Four fields the current generator (`cpp_code_generator.cpp`) cannot emit, and which this export defines: a **rectangular cell stride** (it writes one `TILE_SIZE` into both `tileWidth` and `tileHeight`, which cannot express a 32×16 cell whose `WALL` bitmap is 40 px tall); a **`TILESET_FOOT_Y` table**; an **`ISO_PROJECTION` emitted outside the 4bpp guard**, because gameplay places actors at cells where it draws no tile and gating geometry on a sprite-format flag would break a 4bpp-off build; and **`inline constexpr` rather than `static const`** dimensions, since these cross translation units and initialise the game's own constants, which an internal-linkage constant cannot legally do. (The Tilemap Editor's isometric export has since learned all four, and the demo's room map is now its real output; see the Unreleased documentation entry.) The tileset pool is `uint8_t`, which fixes a latent bug rather than reformatting one: the `uint16_t` art it replaces reached `Sprite4bpp` through a `reinterpret_cast<const uint8_t*>` that silently assumed a little-endian target. Props (`ALTAR`, `PILLAR`) move out of the tileset header into `assets/DungeonProps.h` — they are depth-sorted sprites, never tile-layer entries, and their presence made a 6-tile tileset read as 8. `esp32dev`: Flash `356,901` → `357,081 B` (**+180**), SRAM `24,232` → `24,248 B` (**+16**) — the 49-byte runtime index buffer leaves SRAM, three `TileMap4bpp` objects enter it.
* **Row-Major Paint-Order Predicate (`math::rowMajorIsPainterOrder`, `PIXELROOT32_ENABLE_PROJECTION`)**: a `constexpr` predicate answering whether a `+1` step along either cell axis of a `ProjectionSpec` moves a tile strictly forward on screen (`axisXy > 0 && axisYy > 0`) — the property the projected `drawTileMap` path above depends on, since it iterates cells row-major and never sorts. Strict, not `>= 0`: a zero axis component ties two neighbours at equal screen depth, which row-major then resolves by array order instead of geometry, silently wrong for any sprite that overhangs its cell. The predicate is sufficient, not necessary — `false` means the order is unproven, not wrong, and is correct today for the orthogonal and oblique rows of this header's own `ProjectionSpec` layout table, whose art fills its cell exactly. No runtime or debug-build check is added; enforcement stays caller-side via a `static_assert` at the spec's declaration site, the same shape as `projectionSpecIsValid`. Forwarded into `gameplay::` alongside the rest of the projection surface.

### 🔧 Changed

* **`Entity` grows 4 bytes on 32-bit targets when `PIXELROOT32_ENABLE_DEPTH_SORT=1`** (28 → 32; 8 bytes on 64-bit native), because `depthKey` cannot fit in the single existing pad byte. At `MAX_ENTITIES = 64` that is 256 B worst case. With the flag at its default `0` the field is not declared and `sizeof(Entity)` is unchanged.
* **4bpp and 2bpp sprite blits pack the palette once per sprite instead of once per pixel.** Writing to the 8bpp logical framebuffer requires narrowing each RGB565 palette entry to `RRRGGGBB`; that conversion now runs 16 times (4 for 2bpp) at the top of the blit rather than once per written pixel. A sprite-per-cell isometric room pushes ~37,000 source pixels per frame through this loop against 16 distinct colours, so the inner loop becomes a table read. No pixel changes.
* **A 4bpp/2bpp pixel naming an index beyond its sprite's `paletteSize` now resolves to black.** The blits index all 16 (or 4) palette slots, but only `paletteSize` of them were ever filled, so such a pixel read an uninitialised stack slot — an arbitrary colour that could differ between builds. All four LUT fill sites (`drawSprite` and `drawTileMap`, 2bpp and 4bpp) now zero the tail, matching what `resolveColorWithPalette` already returns for an index it cannot map. Sprites whose data stays inside their declared `paletteSize` are unaffected.
* **`Renderer` records whether its per-frame clear was selective.** `beginFrame()` clears the *entire* framebuffer when the dirty grid is fully dirty or when nothing moved on the previous frame; a per-cell restore after that would leave static layers black outside the dirtied cells. The condition cannot be recovered afterwards — `beginFrame` clears `fullDirty` on its way through — so it is recorded during the call and `StaticLayerSnapshot` falls back to a full copy when a selective restore would be unsound. Costs one `bool` per `Renderer`.
* **`DirtyGrid`'s selective-clear sweep is shared with the new selective restore.** `clearFramebuffer8FromPrev()` and `restoreFramebuffer8FromPrev()` now run the same bit-scanning, run-merging and clipping pass through a file-local template, rather than keeping two copies of it that could drift apart. Behaviour of the existing clear is unchanged.

# 1.9.0

This release introduces the **Gameplay Framework**: a set of building blocks for the parts of a game every project used to hand-roll — grid math, state machines, object pools, event dispatch and room-by-room worlds. Every capability is opt-in behind its own build flag, all default to `0`, and a build that enables none of them compiles to the same binary as 1.8.0.

### ✨ Added

* **Grid Space (`PIXELROOT32_ENABLE_GAMEPLAY_GRID_SPACE`)**: `GridSpec` + conversion helpers turn cell indices into world positions and back, with floor semantics that stay correct at negative coordinates and no division on the hot path. `GridMotion` carries an actor from one cell to the next with sub-cell interpolation, so grid games get smooth movement while the gameplay rules keep reading whole cells. A `constexpr GridSpec` costs zero SRAM.
* **State Machine (`PIXELROOT32_ENABLE_GAMEPLAY_STATE_MACHINE`)**: `StateMachine` runs an actor's states from a `const` table you own, with `onEnter`/`onUpdate`/`onExit` callbacks and immediate, fully drained transitions. The table lives in flash, and a single shared implementation is compiled once no matter how many actor types use it.
* **Object Pool (`PIXELROOT32_ENABLE_GAMEPLAY_OBJECT_POOL`)**: `ObjectPool<T, N>` provides fixed-capacity, zero-heap acquire/release for bullets, enemies, explosions and other churn-heavy entities.
* **Gameplay Events & Interaction Triggers (`PIXELROOT32_ENABLE_GAMEPLAY_EVENTS`, `PIXELROOT32_ENABLE_INTERACTION_TRIGGERS`)**: an engine-owned fixed-capacity event bus lets systems talk without direct coupling, and `InteractionTracker` turns the per-frame contact set into `onEnter`/`onExit` edges — trigger volumes, pickups and proximity checks stop needing per-actor bookkeeping.
* **Room Graphs (`PIXELROOT32_ENABLE_GAMEPLAY_ROOM`)**: `RoomGraph<N>` models a screen-by-screen world as rooms plus cardinal connections, driving camera bounds per room. Rooms authored in the **PixelRoot32 Tilemap Editor** are consumed directly through `buildRoomGraph()` with no parsing and no allocation, and scenes react to movement between them via the new `Scene::onRoomEnter()` hook.
* **Camera Tweens (`PIXELROOT32_ENABLE_CAMERA_TWEEN`)**: `CameraTween<N>` moves the camera along a sequence of waypoints with Linear and quadratic ease-in/out/in-out curves — cutscenes, room pans and focus pulls without per-frame camera code. Fixed-point throughout, so there is no floating-point cost on ESP32-C3.
* **Spatial Queries (`PIXELROOT32_ENABLE_SPATIAL_QUERY`)**: `CollisionSystem::queryRadius()` and `queryBox()` answer "what is near this point" with a collision-layer mask, backed by the existing spatial grid — explosion blasts, aggro ranges and area-of-effect abilities no longer need a manual scan over every actor.
* **Depth Sorting (`PIXELROOT32_ENABLE_DEPTH_SORT`)**: an optional `Scene::DepthComparator` adds secondary ordering *within* a render layer, which is what top-down games need to draw an actor behind or in front of scenery by Y position. Leaving the comparator unset keeps the existing sort behaviour untouched.
* **UI Sprite Elements**: `UISprite` draws a single sprite (1/2/4 bpp) as a first-class UI element, so icons gain `setVisible()`, layout placement and `setFixedPosition()` instead of being hand-drawn in a `draw()` override. `UISpriteRow` renders a whole value-driven icon row — hearts, lives, keys, ammo — from one element and one entity, including half and quarter steps.
* **Multi-Hit Tiles**: `TileConsumptionHelper` gains `requiredHits` and `applyHit()`, so a tile can take several hits before it is consumed (breakable blocks, armoured walls) while the caller keeps ownership of the counter.
* **Per-Pixel Tile Collision**: new `TilePixelCollision` helper answers per-pixel solidity by decoding a 4bpp tile bitmap — `isTilePixelSolid()` / `isWorldPixelSolid()` with an optional morphological erosion radius, so top-down games ignore transparent "dead" pixels without enabling the physics simulation. Stateless and allocation-free.

### 🔧 Changed

* **Shared SPI Bus Contract (API)**: new public `TFT_eSPI_Drawer::waitForPendingDMA()`. **Any code that touches the SPI bus, the TFT, or frees/reallocates the DMA line buffers must call it first.** The engine already wires it for the touch bridge, `freeScalingBuffers()`, the destructor, `init()` and `setRotation()`; integrations that add another peripheral to the shared bus (SD card, second display, raw SPI sensor) must add the same call. No-op when nothing is pending.
* **Shared APU 2.0.0**: the engine now consumes `gperez88/PixelRoot32-APU@^2.0.0` (up from `^1.0.1`), which brings NES-accurate APU emulation (frame counter, length/linear counters, sweep and envelope units, configurable soft-clip and HPF). Three breaking points for direct consumers, all on the audio side: TRIANGLE is quantised to 4-bit NES levels by default (`voice.triangleQuantize4Bit = false` to opt out), the integer/Q15 render path is ~4.4× louder on no-FPU targets (ESP32-C3), and the NOISE LFSR now seeds to `0x7FFF`. All engine-facing audio APIs are unchanged.

### 🐛 Fixed

* **Fades and Wipes Shifted Hue on Hardware**: transition blending scaled the packed 8bpp colour byte as a single value, carrying bits across channel boundaries — a fade rotated the hue instead of dimming it (a brown cave turned blue mid-fade). Every blend now scales per channel. The RGB565 wipe feather had the same defect and was wrong on all platforms, native included.
* **Transitions Requested From `restartState()`**: a scene transition requested from a `restartState()` callback was dropped instead of being applied.
* **Multi-Hit on Non-Collectible Tiles**: `TileConsumptionHelper` rejected tiles that were not flagged collectible, blocking the breakable-block use case.
* **DMA Block Size Never Reached Its Default**: `buildScaleLUTs()` tested a line buffer that had not been allocated yet and therefore always downgraded to `PIXELROOT32_TFT_ESPI_LINES_PER_BLOCK_FALLBACK`. `PIXELROOT32_TFT_ESPI_LINES_PER_BLOCK=60` is now actually reachable, so the documented default finally applies. The fallback still applies when DMA-capable internal RAM is tight, and now logs when it does.
* **API Reference Completeness**: the documentation generator no longer misattributes members or drops public types from the generated reference.

### ⚡ Performance

* **Deferred DMA Wait (TFT_eSPI)**: `sendBufferScaled()` now leaves the frame's last DMA block in flight and flushes it at the top of the next call, so the tail of the SPI transfer overlaps the next frame's update and draw work. Frame cost becomes `max(CPU, transfer)` instead of `CPU + transfer`. Always on; no build flag.
* **1bpp Direct Framebuffer Path**: 1bpp sprites — all text, `MultiSprite` layers and 1bpp tilemaps — now write the 8bpp framebuffer directly instead of issuing a virtual `drawPixel()` per set pixel (~40–100 cycles → ~4–8). The colour pack is hoisted out of both loops and empty rows are skipped. The virtual path remains as the fallback for surfaces without an 8bpp buffer (U8G2, SDL2).
* **12-bit RGB444 Wire Format (opt-in, experimental)**: new `PIXELROOT32_TFT_12BIT_COLOR` (default `0`) sends the frame as 12-bit RGB444, two pixels per three bytes, cutting 25% of the SPI bus time (240×240: 23.04 → 17.28 ms, 43.4 → 57.9 FPS ceiling; 240×320: 32.6 → 43.4 FPS) and shrinking each DMA line buffer by 25% (28,800 → 21,600 bytes at 60 lines on a 240-wide panel) net of a 768-byte pair LUT. No colours are lost: the 8bpp RGB332 framebuffer carries at most 256 distinct colours and all of them survive truncation to 4 bits per channel without a collision — though the absolute shade shifts slightly on red and green (blue is exact), so it is not bit-exact. Only applies when `PHYSICAL_DISPLAY_WIDTH % 4 == 0`; other widths keep RGB565 and log a warning. **Not yet verified on hardware** — the panel accepting `COLMOD 0x03`, the rendered result and the predicted FPS gain are all unvalidated, which is why the flag ships off.
* **Tile-to-World Conversion**: `tileToWorldPosition()` no longer round-trips through `float`, removing soft-float work from tile-heavy code on FPU-less targets.

### 🎮 Examples

* **bomberbot**: an original bomberman-style game (all CC0 art) built on the new framework — interpolated grid movement, deterministic seeded board generation, bounded chain-reaction explosions, PRNG enemy AI, power-ups, HUD and audio.
* **midway_clone**: a vertically scrolling shooter with a camera driven every frame and `ObjectPool`-backed bullets, enemies and explosions. Ships with profiling enabled and documents where the ESP32 frame budget actually goes when the camera never stops moving.
* **legend_of_clone**: an 8-bit-style screen-by-screen overworld and dungeon — two scenes over a shared room-grid base, scrolling room transitions with input lockout, fade between scenes, flash-resident 4bpp tilemaps with static caching, dual palette mode and per-tile collision tables.
* **room_screen**: the smallest possible `RoomGraph` demo — two rooms, `buildRoomGraph()` from exported room data, camera bounds per room.
* **Framework Adoption in Existing Examples**: `snake` and `2048` now derive their board geometry from `GridSpace`; `flappy_bird` and `metroidvania` run their game and player states through `StateMachine`; `physics` demonstrates layer-aware radius queries, `metroidvania` the interaction triggers and event bus, `bomberbot` Y-axis depth sorting, and `camera` the camera effects and tweens. Each documents the flag it needs, so they double as adoption references.
* **Example Catalogue Consolidated**: the example set is now 16 projects, each covering a capability no other example covers, and `examples/README.md` carries a flag-to-example table so every opt-in capability has a named demonstration. `space_invaders` and `tic_tac_toe` were removed (every engine feature they exercised is covered by `midway_clone`, `metroidvania` and `2048`), and `camera-effect-demo` was folded into `camera`, where the effects run over a scrolling world instead of a static menu.

### 📚 Documentation

* **Gameplay Framework Guides**: per-capability pages covering the build flags, byte budgets, the session-state pattern, cell-occupancy recipes and the ordering hazards worth knowing before you wire a state machine into `update()`.
* **ESP32 Performance Audit** (`docs/performance-audit-esp32.md`) and a new **Display Bandwidth** section in `docs/guide/performance/esp32-performance.md`, covering the per-panel FPS ceilings, the deferred DMA wait, the shared SPI bus contract and the RGB444 flag.
* **Tool Suite**: documentation now covers the Tool Suite, including the SFX Editor and the Tilemap Editor's room export format.

### 🧪 Testing & QA

* Unit coverage for every new gameplay capability (grid math, state machine, object pool, event bus, interaction tracker, room graph), the UI sprite elements, camera tweens and layer-aware spatial queries.
* **1bpp Path Parity**: `test/unit/test_graphics/test_renderer_sprite1bpp.cpp` asserts the direct-framebuffer and virtual branches produce identical output.
* **RGB332 → RGB444 Bijectivity**: `test/unit/test_rgb444/test_rgb444.cpp` asserts all 256 framebuffer colours stay distinguishable through the 12-bit packing, mirroring TFT_eSPI's colour expansion so the property can be checked without the library.

# 1.8.0

### 🔊 Audio — Shared APU Library (extract-apu)

* **PixelRoot32-APU Dependency**: The APU core (`ApuCore`, audio types, oscillator/mixer LUTs, SPSC command queue) now lives in the shared [PixelRoot32-APU](https://registry.platformio.org/libraries/gperez88/PixelRoot32-APU) library (`gperez88/PixelRoot32-APU@^1.0.1`), consumed by both the engine and the PixelRoot32 Tool Suite. The engine headers under `include/audio/` re-export the library, so games keep compiling with the same includes and `pixelroot32::audio` namespace — no source changes required.
* **Single ABI Source**: Engine and Tool Suite parity is now guaranteed by the library version pin instead of the retired hand-maintained Tool Suite mirror.
* **Transport Superset (from Tool Suite convergence)**: New `MUSIC_UPDATE_TRACKS` and `MUSIC_SEEK` commands with loop-aware `resyncTrackSequencerToTick`, transport tick getters (`getMusicGlobalTick` / `getMusicPlayStartTick`) and `executePlayEvent` gate override.
* **Percussion Fix**: `INSTR_KICK.noisePeriod = 60` / `INSTR_SNARE.noisePeriod = 15` now actually match the values documented in the 1.7.0 changelog — 1.7.0 shipped them swapped. Existing content that relied on the swapped timbre will sound different (kick deeper, snare brighter).
* **Note Duration Clamp**: Sequencer note gate is now `max(duration, 0.05) / tempoFactor` (previously zero-length notes could produce inaudible gates).
* **Q15 Path Correctness**: Master volume is applied before the compressor/LUT stage (numeric equivalence with the float path); duplicate float mixer branches merged; unified FPU detection via `PR32_APU_HAS_FPU`; APU diagnostics routed through `core/Log.h` via the library's injectable log handler.
* **Scheduler Cleanup**: `DefaultAudioScheduler::stop()` now silences `generateSamples()` output until `start()` resumes; removed dead FreeRTOS task-handle code from `ESP32AudioScheduler`.

### 🎮 Examples

* All 15 example projects declare the shared APU library alongside the engine in `lib_deps`.

# 1.7.0

### 🔊 Audio — Voice Allocation & Sequencer

* **4+4 Voice Partition**: `ApuCore` reserves slots **0–3** for sequencer melodic tracks (`trackIdx → slot` in O(1)) and slots **4–7** for sequencer percussion (NOISE + drum kit preset) and `PLAY_EVENT` SFX. Voice stealing is limited to the SFX subpool so melodic voices are not interrupted by effects.
* **Anti-Steal Melodic Policy**: Melodic tracks that share the same `WaveType` no longer steal voices from each other; SFX cannot interrupt long melodic notes (aligned with Tool Suite / upstream v2 behavior).
* **Stacked Percussion Hits**: `MusicNote.duration == 0` allows multiple hits on the same sequencer step without advancing time (Kick/Snare/Hi-Hat on the NOISE track). Only **`Rest + noise preset`** counts as a percussion hit; plain rests on NOISE remain silence.
* **Track-Scoped Note-Off**: Melodic note-off triggered by `Rest` applies only to the slot assigned to the track that processed the event.
* **Tempo-Factor Short Notes Fix**: When `tempoFactor > 1` truncates a note duration to 0 ticks, the sequencer clamps to a minimum of 1 tick, preventing infinite loops (regression seen with Space Invaders-style accelerated BGM).
* **Drum Preset Timbre**: Tuned `noisePeriod` for `INSTR_KICK` (60) and `INSTR_SNARE` (15) for clearer kick/snare character.

### 🔊 Audio — SFX Synthesis Capability

Additive `AudioEvent` ABI (no breaking changes for existing banks; new fields default to null/0):

* **Noise Period Sweep**: Continuous noise-period modulation for richer percussion and FX textures.
* **Looping SFX & Stop**: Continuous `loop` playback with `STOP_CHANNEL`, plus steal ranking that prefers reclaiming looped voices when the SFX subpool is full.
* **Sweep Curves**: `SweepCurve` supports Linear and Exponential pitch/parameter sweeps.
* **Breakpoint Tables (`SfxBreakpoint`)**: Duty stepped hold for PULSE (ignores `dutySweep` when active) and multi-breakpoint pitch envelopes (≥2 points supersede single-segment sweep). FPU and Q15 paths; no heap allocation in `generateSamples`.
* **`playSfxBank` Helper**: Header-only helper to play events from an SFX bank with less boilerplate.

Out of scope (by design): 4-bit Triangle/envelope quantization and DPCM / NES hardware emulation.

### ⚡ Performance & Platform

* **SPSC Queue Simplification**: Removed the CAS retry loop from `AudioCommandQueue::enqueue` (single-producer SPSC queue).
* **SDL2 Frequency Negotiation**: Opening the audio device now allows `SDL_AUDIO_ALLOW_FREQUENCY_CHANGE` for more reliable host audio setup.

### 🎮 Examples

* **Space Invaders Stability**: Scene arena increased from **4096 → 8192** bytes, with null checks after `arenaNew`. Restarting the slow BGM now calls `setBPM(150)`.

### 📚 Documentation

* **Voice Allocation Policy**: Documented the 4+4 partition and stealing rules in `docs/architecture/audio-subsystem.md`.

### 🧪 Testing & QA

* **Voice Partition & Sequencer Regression**: Unity coverage for the 4+4 partition, anti-steal melodic policy, stacked zero-duration percussion, SFX subpool `stopAll`, and short notes under accelerated `tempoFactor`.
* **SFX Synthesis Coverage**: Unit tests for duty stepped hold and multi-breakpoint pitch envelope behavior in `ApuCore`.

# 1.6.1

### 🏀 Physics

* **Platform edge standing**: Restored symmetric top-surface depenetration guard so narrow hitboxes are not pushed horizontally off static platform edges. `hasTopSurfaceSupport()` validates horizontal foot overlap (center-X gate retained for kinematic movers only). `slide`/`applySnapStep` accept top-surface floor when corner normals are lateral.
* **One-way platform edges**: `validateOneWayPlatform()` accepts lateral narrow-phase normals when feet align with the tile top (including landing penetration from `moveAndCollide`). Slide remainder uses floor normal at edge contacts so actors are not ejected off the platform. Kinematic `moveAndCollide` passes motion-start foot height for one-way probes and accepts deep vertical contacts when the move began on the surface.

# 1.6.0

### 🎨 Graphics & Scene Transitions

* **Camera Effects System**: Added support for camera shake, punch, and offset effects to improve gameplay feedback while maintaining deterministic behavior and zero-allocation operation on ESP32-class hardware.
* **Expanded Scene Transitions**: Added configurable Iris and Diagonal Wipe transitions alongside the existing Fade transition system. Diagonal wipes support four directional modes, while Iris transitions now support directional scene changes for side-scrolling games.
* **Transition Rendering Improvements**: Added smooth interpolation, hold-frame support, edge feathering, and RGB565-optimized rendering paths for improved visual quality and embedded performance.

### 🏀 Physics

* **Moving Platform Support**: Enhanced kinematic controllers with moving platform interaction, floor velocity inheritance, and top-surface floor tracking (edge detachment when leaving the platform top; optional `setStrictTopSurfaceFloor(false)` for custom edge-anchor mechanics).
* **Custom Hitboxes**: Added support for hitbox offsets and custom hitbox dimensions independent from entity size, providing greater flexibility for collision design.
* **Collision & Movement Improvements**: Improved collision handling, depenetration, safe-margin processing, and frame-rate independent character movement.

### 🏗️ Scene Management

* **Scene Reinitialization Support**: Added a scene reset lifecycle mechanism that allows safe reuse of scene instances across repeated scene transitions without requiring reconstruction.
* **Initialization Robustness**: Scene initialization is now idempotent, improving reliability when switching between previously loaded scenes.

### ⚡ Performance & Optimization

* **ESP32 Rendering Optimizations**: Optimized transition rendering and camera effect processing for resource-constrained hardware.
* **Rendering Cache Preservation**: Camera effects now integrate with the existing tilemap caching pipeline without invalidating static layer optimizations.

### 🧪 Testing & QA

* **Expanded Coverage**: Added comprehensive unit, integration, and regression tests covering scene transitions, camera effects, physics behavior, and scene lifecycle management.

## 1.5.0

### 🚀 Rendering Performance & Graphics

- **Dirty Regions Pipeline**: Introduced `DirtyGrid` optimization featuring a double dirty grid system to eliminate mandatory full-frame redraws. Uses selective row-run 8bpp clearing and `__builtin_popcount` optimizations to drastically reduce memory bandwidth and CPU overhead on ESP32.
- **Static Tilemap Integration**: Integrated Dirty Regions with `StaticTilemapLayerCache` for fast-path `memcpy` background restores. Added `LayerType` (Static vs. Dynamic) for intelligent dirty marking and optimized animated tile tracking.
- **Robustness & Refactoring**: Improved error handling for `DirtyGrid` memory allocations and simplified framebuffer clearing loop conditions for better maintainability.

### 🔊 Audio System

- **No-FPU Optimizations**: Added Q15 fixed-point implementations for LFO (triangle waves, tremolo, vibrato) and High-Pass Filter (HPF) to enable high-performance audio synthesis on platforms without a floating-point unit (like ESP32-C3), completely avoiding slow soft-float operations.
- **Audio Hot Path Optimization**: Replaced conditional branching in wave generation with a static function pointer array dispatch, significantly reducing branch mispredictions during audio rendering.
- **Configurable Block Size**: Added an optional `blockSize` parameter to `AudioScheduler::init()` for platform-specific tuning (e.g., 128 samples for ESP32-C3 vs 256 for FPU platforms).

### 🎮 Examples

- **2048 Puzzle Game**: Added a complete 2048 clone showcasing grid mechanics, UI layout elements, NES-style sound effects, and dual-platform support (Native SDL2 with keyboard / ESP32-CYD with touch).

### 🧪 Testing & QA

- **Collision System Tests**: Added comprehensive unit tests verifying sensor contacts, velocity integration, penetration correction, and boundary scenarios.
- **Expanded Coverage**: Expanded test coverage across multiple systems including `AudioScheduler`, `DrawSurface`, `SceneManager`, `InputManager`, `TileAnimationManager`, `DisplayConfig`, and `TouchStateMachine`.
- **Meaningful Assertions**: Replaced placeholder assertions with exact value verification and expanded edge case handling across the testing suite.

### ⚡ Memory Optimization

- **`InputConfig` Fixed-Size Arrays**: Replaced `std::vector` with `std::array<T,N>{}` in `InputConfig` to eliminate heap allocation, prevent memory fragmentation, and ensure deterministic O(1) access times on ESP32. Added `static_assert` compile-time validation and template variadic constructor that auto-deduces input count, removing the need for explicit `count` parameter.

> **Migration guide**: [MIGRATION_v1.5.0](docs/migration/migration-v1-5-0.md)

## 1.4.0

### 🔊 Audio System

- **Single-Core ESP32 Optimization**: Added `isSingleCore` detection for ESP32 audio backends, increasing task priority and reducing buffer size on single-core systems. Replaced delays with `taskYIELD()` for better CPU sharing. Implemented Q15 fixed-point envelope generation (`tickEnvelopeQ15`) for RISC-V cores without FPU, eliminating floating-point operations in the per-sample audio loop.
- **Dynamic Voice Pooling**: Refactored `ApuCore` from fixed channels to dynamic voice pool supporting up to 8 simultaneous voices with voice stealing logic. Introduced `VoiceType` enumeration for consistent allocation.
- **Enhanced Waveform Support**: Added SINE and SAW waveforms with optional linear frequency sweep for PULSE and TRIANGLE types. Multi-track layering now supports additional voices in `MusicPlayer`.
- **Game Audio Overhaul**: Replaced simple Atari-style BGM with layered NES-style tracks (triangle bass, pulse arpeggio, noise drums) in Brick Breaker, Space Invaders, and Tic-Tac-Toe. Added dynamic BGM tempo scaling based on game state, richer SFX with instrument presets and sweeps.
- **Music Demo Update**: Replaced single melody with four distinct multi-part tracks (Classic Arcade, Adventure, Action, Arpeggio) with dedicated asset files and enhanced documentation.
- **Audio Profiling Fix**: Guarded audio profiling logs with `PIXELROOT32_ENABLE_AUDIO` macro to prevent compilation errors when audio subsystem is disabled.

### 🎨 UI/Graphics

- **Scalar Casting Fix**: Added explicit cast to `int` before `int16_t` in UI touch elements to prevent precision loss when converting `Scalar` values to integer coordinates.

### 📚 Documentation

- **Structure Restructuring**: Reorganized docs into modular directories (architecture, api, guide, reference, migration, philosophy)
- **New Guides**: Added guides for testing, resolution scaling, multi-palette, tilemaps, platform config, and getting started
- **API Documentation**: Generated auto-generated API docs for core, graphics, audio, input, physics, and driver components
- **API Reference Refactoring**: Simplified and clarified API reference structure with better navigation
- **Doxygen Comments**: Added comprehensive Doxygen documentation to key engine headers
- **Tools Documentation**: Created documentation for sprite compiler and tilemap editor
- **Architecture & Visualization**: Enhanced architecture docs with diagrams and Mermaid visualizations
- **Link Updates**: Fixed broken links and updated all docs to reference new structure

## 1.3.0

### 🔊 Audio System Overhaul

- **Multi-Track Music Player**: Added support for up to 4 simultaneous music tracks (main + 3 sub-tracks) with NES-style tick-based synchronization for precise timing control.
- **ADSR Envelopes & LFO Modulation**: Full ADSR state machine (Attack/Decay/Sustain/Release) and LFO modulation with pitch (vibrato) and volume (tremolo) targets for expressive instrument sounds.
- **ApuCore Architecture**: Centralized audio synthesis, mixing, and sequencing core for consistent behavior across all platforms (ESP32 and Native).
- **Optimized Instrument Presets**: Refined default presets with improved sonic character — punchier percussion (kick, snare, hi-hat), more expressive melodic leads, and better mix clarity.
- **NES-Style Noise**: Support for short-mode LFSR (93-step metallic noise) and duty cycle sweeps on pulse channels for authentic retro sounds.

### ⚡ Performance & Profiling

- **Audio Peak Profiling**: New profiling API to capture audio peak statistics in a ring buffer for real-time diagnostics.
- **Multi-Producer Command Queue**: Enhanced audio command queue to support multiple producers with improved thread safety.
- **Sequencer Note Limits**: Added per-frame note limits to prevent CPU spikes during dense musical passages.

### 📚 Documentation

- **Audio API Clarifications**: Updated documentation to clarify that `instrumentToFrequency()` returns LFSR clock rates for the NOISE channel, not musical pitch frequencies.

## 1.2.2

### 🔊 Audio

- **NES-Style Deterministic Noise**: Replace legacy random-based noise with 15-bit LFSR for deterministic noise patterns matching authentic NES sound behavior.
- **Performance Limits**: Add `MAX_NOTES_PER_FRAME=8` limit to music sequencer to prevent CPU spikes during dense musical passages.
- **Fixed-Point Volume**: Pre-compute master volume as Q16 fixed-point for faster LUT mixing path.
- **ESP32 I2S Buffer**: Increase buffer size to 1024 samples to match native configuration and improve audio stability.
- **ESP32 DAC Optimization**: Use `dacWrite()` for direct register access instead of higher-level abstractions.
- **Performance Metrics**: Add metrics collection when profiling is enabled for audio system analysis.
- **Noise Timing Control**: Introduce `noisePeriodSamples` and `noiseCountdown` for better control of noise generation timing.
- **Command Queue Overflow Handling**: Update `ESP32AudioScheduler` to handle command queue overflow and log warnings when commands are dropped.
- **Interface Refinement**: Adjust `AudioEngine` and `AudioScheduler` interfaces to streamline audio event processing and sample generation.

### 🎨 Graphics & Animations

- **Tile Animation Wall-Clock Pacing**: Update `TileAnimationManager` to support wall-clock pacing with `step(deltaTimeMs)` for improved animation timing independent of frame rate.
- **Framebuffer Redraw Optimization**: Introduce `shouldRedrawFramebuffer()` in `Scene` to conditionally skip `draw()` and `present()` calls when visual state hasn't changed, reducing unnecessary rendering.
- **Visual Signature Computation**: Add efficient visual signature computation to determine framebuffer changes, avoiding redundant redraws.
- **Frame Duration Documentation**: Enhance documentation for `frameDuration` in `TileAnimation` to clarify its relation to logical ticks and animation pacing.
- **Example Optimization**: Refine `AnimatedTilemapScene` example code to demonstrate new optimizations and caching behavior.

### 🏀 Physics

- **Centralized Integration**: Move velocity integration from `Actor::update()` to `CollisionSystem::update()` ensuring single integration path where velocities are updated before positions.
- **Invisible Entity Optimization**: Skip invisible entities in collision detection to improve performance.
- **MAX_STEPS_NORMAL Reduction**: Reduce `MAX_STEPS_NORMAL` from 2 to 1 for ESP32-C3 stability while maintaining simulation accuracy.
- **Unit Test Updates**: Adjust unit tests to reflect new integration flow and updated physics behavior.

### ⚡ API & Architecture

- **TFT_eSPI Configuration**: Add new configuration options `PIXELROOT32_TFT_ESPI_LINES_PER_BLOCK` and `PIXELROOT32_TFT_ESPI_LINES_PER_BLOCK_FALLBACK` to optimize DMA line transfers.
- **Tilemap Optimization Removal**: Delete `TileCache` and `ChunkManager` classes to streamline graphics rendering, updating documentation to emphasize the `StaticTilemapLayerCache` approach instead.
- **Physics Example Config**: Update physics example configs and fix namespace usage for consistency.

### 📚 Documentation & QA

- **Audio Architecture Updates**: Update documentation to reflect noise implementation changes, remaining limitations, and audio architecture refinements.
- **API Documentation**: Update API references to clarify `StaticTilemapLayerCache` usage and improve examples for dynamic and static layer handling.
- **Refined Comments**: Update comments in `AnimatedTilemapScene` to accurately reflect caching behavior and animation management.

## 1.2.1

### 🏀 Physics

- **Fixed Timestep Scheduler**: Implement `PhysicsScheduler` using a time accumulator pattern to keep physics simulation stable at 60Hz regardless of frame rate fluctuations. Improves consistency on ESP32 where WiFi/BT interrupts can cause uneven frame pacing.
- **Scene Integration Update**: Replace direct `CollisionSystem::update()` calls in `Scene` with the new scheduler-based physics update flow.
- **Physics Optimizations**: Add adaptive step limiting (2 normal steps, 4 catch-up steps), velocity clamping, damping support, and fast reciprocal square root optimizations for more stable and efficient simulation.

### 🎮 Examples

- **Space Invaders Example**: Add a complete Space Invaders clone showcasing discrete grid-based player movement with `KinematicActor`, alien formation movement with step-based animation, projectile object pooling with `RigidActor`, bunker defense using `StaticActor`, swept-circle collision detection, procedural audio, and multi-platform support for native/SDL2 and ESP32/TFT_eSPI.
- **Brick Breaker Example**: Add a full breakout-style sample with paddle, ball, destructible bricks, layer-based collision filtering, audio synthesis with SFX and background music via `MusicPlayer`, particle effects, starfield and explosion visuals, HUD for score and lives, and multi-platform support for native/SDL2 and ESP32 (ST7789 + I2S/DAC).
- **Runtime Allocation Improvements**: Use object pooling in gameplay systems such as projectiles and bricks to avoid runtime heap allocations in sample games.

### ⚡ Architecture & Build

- **Fixed Physics by Default**: Update build flags across all profiles to enable the fixed timestep scheduler by default.

### 📚 Documentation & QA

- **Documentation Expansion**: Extend engine and example documentation to cover the new fixed timestep workflow and sample game setups.
- **Unit Test Coverage**: Add comprehensive unit tests for the fixed timestep scheduler and related physics behavior.

## 1.2.0

### ⚡ Architecture & Build

- **Refactor Physics Conditionals**: Switch from compile-time `constexpr` checks to preprocessor macros for physics module conditionals to allow runtime configuration. Enables optional inclusion of physics functionality at build time.
- **Namespace Cleanup**: Replace `using namespace` directives with namespace aliases and selective `using` declarations. Update style guide with detailed namespace usage rules and examples while maintaining code clarity.

### 🎨 Graphics & Animations

- **ILI9341 Display Support**: Add ILI9341 display type enum values and integrate into display factory. Conditionally compile mock SDL2 events only for native platform.
- **Static Tilemap Layer Cache**: Introduce `StaticTilemapLayerCache` to snapshot logical framebuffer for static 4bpp tilemap layers, enabling fast path rendering on ESP32 with `TFT_eSPI_Drawer`. Reduces per-frame redraw overhead by restoring static layers via `memcpy` and only redrawing dynamic layers when camera is stable. Add `PIXELROOT32_ENABLE_STATIC_TILEMAP_FB_CACHE` build flag (default enabled).
- **Tile Animation Config Fix**: Fix tile animation enable flag to properly respect the `PIXELROOT32_ENABLE_TILE_ANIMATIONS` define, defaulting to false when undefined.

### 🔢 Math

- **Deterministic PRNG System**: Implement global PRNG functions (`rand01`, `rand_int`, `rand_chance`, etc.) with Xorshift32 algorithm. Add thread-safe `Random` struct for independent RNG instances with bias-free integer generation using rejection sampling. Optimize `Fixed16` path to avoid float operations. Include comprehensive test suite covering determinism, distribution, and edge cases.

### 🎮 Input

- **Touch Pipeline & ESP32 CYD Support**: Implement hardware-agnostic touch abstraction (`TouchPoint`, `TouchCalibration`, `XPT2046`/`GT911` adapters) and `TouchManager` polling with fixed-size buffers. Add gesture event system: `TouchStateMachine`, `TouchEventQueue`, `TouchEventDispatcher`, and `TouchEvent` types with consume/propagate semantics (UI-first, then scene). Integrate with `Scene::processTouchEvents` and `onUnconsumedTouchEvent`. Support ESP32-2432S028R (CYD) XPT2046 on GPIO bit-bang SPI (`XPT2046_USE_GPIO_SPI`), optional axis swap/mirror, raw-range mapping, and TFT_eSPI touch bridge path for shared-bus builds. Wire PhysicsDemo and `esp32cyd` platform (calibration before init, debug touch marker under `PIXELROOT32_ENABLE_DEBUG_OVERLAY`).

> [TOUCH_INPUT](docs/architecture/touch-input.md)

### 🎨 UI

- **Function Pointer Callbacks**: Change `UIButton` callback from `std::function<void()>` to `ButtonCallback` (function pointer). Add normalized constructor to `UITouchButton` using `Vector2` parameters. Consolidate `UIElementVoidCallback`, `UIElementBoolCallback` type definitions in `UIElement` to avoid duplication. Remove `<functional>` include to reduce binary size and heap allocations.
- **Touch UI Components**: Add `UITouchButton` with `autoSize` method for dynamic width adjustment, `UITouchCheckbox` for touch-optimized checkbox functionality, and `UITouchSlider` with drag support and value callbacks. Update `UIManager` to manage non-owning pointers for touch widgets.

> **Migration guide v1.1.0 → v1.2.0**: [MIGRATION_v1.2.0](docs/migration/migration-v1-2-0.md)

## 1.1.0

### 🎨 Graphics & Animations

- **Multi-Palette Tilemap Support**: Added functionality for multi-palette tilemaps with new methods to initialize and manage background palette slots. Enables per-cell palette indexing for enhanced visual flexibility.
- **Multi-Palette Sprite Support**: Introduced sprite palette slot bank (similar to background system) for 2bpp/4bpp sprites. New `drawSprite` overloads with `paletteSlot` parameter while maintaining backward compatibility.
- **Tile Animation System**: Implemented `TileAnimation` and `TileAnimationManager` classes for frame-based tile animations (water, lava, etc.) with O(1) frame resolution using PROGMEM animation definitions and fixed-size lookup table. Complies with zero-allocation policy for ESP32.

### 🎮 Physics

- **One-Way Platform Collision**: Implemented spatial crossing detection for one-way platforms using position history tracking and pipeline reordering. Actors can jump through platforms from below.
- **Sensor Support in Kinematics**: Updated `moveAndCollide` to skip sensor actors during kinematic movement while still triggering `onCollision` events.
- **TileCollisionBuilder**: New builder class that creates static or sensor physics actors from tile behavior layers, storing tile coordinates and flags in user data.

### ⚡ Architecture & Build

- **Modular Compilation System**: Added `PIXELROOT32_ENABLE_*` flags for conditional subsystem inclusion (audio, physics, UI, particles), significantly reducing firmware size and RAM usage on embedded platforms.
- **Conditional Logging**: Implemented unified `log()` calls with `PIXELROOT32_DEBUG_MODE` flag. No-op log functions when debug mode is disabled for production builds.
- **PlatformIO Profiles**: Added platformio profiles for different subsystem combinations.

### 📚 Documentation

- **Touch input**: Added [touch-input.md](docs/architecture/touch-input.md) (pipeline, calibration, scene integration). Extended [API Reference](docs/api/index.md) Input module and Scene touch hooks; [Architecture Overview](docs/architecture/overview.md) documents touch as parallel to `InputManager`.

> **Migration guide v1.0.0 → v1.1.0**: [MIGRATION_v1.1.0](docs/migration/migration-v1-1-0.md)

## 1.0.0

First stable release. Complete performance overhaul and API stabilization.

### 🚀 Rendering Performance

- **TFT DMA Pipelining**: Double-buffered pipeline for `TFT_eSPI_Drawer` — CPU processes next block while DMA transmits current one. **~43 FPS** stable on 240×240 displays @ 40MHz (up from ~14 FPS).
- **Fast-Path Kernels**: OLED 2x bit-expansion LUT (U8G2); TFT row duplication with 32-bit native access and `memcpy` for vertical scaling.
- **I2C 1MHz**: Official support in `DisplayConfig` for sustained **60 FPS** on OLED (SSD1306/SH1106).

### 🎮 Physics (Flat Solver 1.0)

- **Broadphase**: Uniform grid (32px cells) with static shared buffers to reduce DRAM usage.
- **KinematicActor**: Rewrote `moveAndSlide` and `moveAndCollide` with binary search, wall sliding, and accurate collision normal detection.
- **Stable stacking**: Baumgarte correction, iterative position relaxation, fixed timestep 1/60s.
- **Godot-style API**: `KinematicCollision`, actor types `Static`/`Kinematic`/`Rigid`. Renamed `PHYSICS_RELAXATION_ITERATIONS` → `VELOCITY_ITERATIONS`.

### 🔢 Math System (Scalar / Fixed-Point)

- Numeric abstraction layer: `Scalar` = `float` on ESP32-S3 (FPU) or `Fixed16` (Q16.16) on C3/S2/C6.
- `Vector2`, `Rect`, and physics unified under `Scalar`. ~30% FPS gain on C3/S2 by eliminating software float emulation.
- `MathUtil`: `fixed_sqrt`, `fixed_sin`, `fixed_cos`, `toScalar()`.

### 🛠️ Other

- **Memory**: Explicit `MALLOC_CAP_DMA` support in drivers; broadphase buffer reuse across frames.
- **C++17**: Migrated from C++11.

> **Migration guide v0.8.1-dev → v1.0.0**: [MIGRATION_v1.0.0](docs/migration/migration-v1-0-0.md)

## 0.8.1-dev

- **Engine Optimization & Fixes**:
  - **Critical Fix**: Resolved a double-buffer send issue in the ESP32 render loop where `drawer->present()` was being called redundantly after `renderer.endFrame()`, saving ~23ms per frame.
  - **Performance**: Disabled periodic Serial logs (Heartbeat, DMA Profiling) to eliminate stuttering during gameplay.

## 0.8.0-dev

- **Display Pipeline Optimization & Scaling**:
  - **TFT_eSPI Driver**:
    - Implemented **Parallel DMA Pipeline**: Decoupled SPI transmission from CPU rendering, allowing the next block to be processed while the previous one is sending. This significantly improves FPS.
    - **1:1 Fast Path**: Added a dedicated, optimized rendering path for scenarios where logical resolution matches physical resolution (or uses only offsets), bypassing scaling LUTs and using 32-bit memory writes for speed.
    - **Optimized `scaleLine`**: Rewrote the scaling logic with aggressive loop unrolling (8x) and forced Lookup Tables (LUTs) into internal RAM (`MALLOC_CAP_INTERNAL`) to eliminate flash latency.
    - **Reduced Latency**: Removed artificial `vTaskDelay` in the main loop, replacing it with `yield()`, unlocking potential FPS.
    - **Configurable DMA Buffer**: Added `LINES_PER_BLOCK` constant (tuned to 20 lines) to balance RAM usage vs. interrupt overhead.
  - **U8G2 Driver (OLED)**:
    - **Native XBM Support**: Refactored the internal buffer to be row-aligned and compatible with XBM format.
    - **Zero-Copy Rendering**: Replaced per-pixel drawing with direct `drawXBM` calls, massively reducing CPU overhead for monochrome displays.
    - **Optimized Scaling**: Implemented a fast scaling algorithm that writes directly to a temporary physical buffer in XBM format, enabling single-call updates to the display.

## v0.7.0-dev

- **Unified Platform Configuration & Hardware Decoupling**:
  - Consolidated global configuration files into `include/platforms/` (`PlatformCapabilities.h`, `PlatformDefaults.h`, `EngineConfig.h`).
  - Implemented bridge headers with `#pragma message` warnings for backward compatibility.
  - Added `PlatformDefaults.h` to manage target-dependent feature defaults (e.g., DAC support).
  - Fixed build failures on ESP32-S3 and other modern variants by conditionally compiling the DAC audio backend only for classic ESP32 [PR #49](https://github.com/PixelRoot32-Game-Engine/PixelRoot32-Game-Engine/pull/49).
  - Removed hardcoded CPU core IDs, replacing them with `PR32_DEFAULT_AUDIO_CORE` and `PR32_DEFAULT_MAIN_CORE` macros for configurable task affinity.
  - Added explicit feature guards for audio backends (`PIXELROOT32_USE_I2S_AUDIO`, `PIXELROOT32_NO_DAC_AUDIO`) to support modern ESP32 variants (e.g., ESP32-S3).
- **Graphics Extensibility & Ownership Management**:
  - Introduced `BaseDrawSurface` class with default primitive implementations to simplify custom driver development.
  - Added `U8G2_Drawer` implementation for monochromatic OLED display support via the U8G2 library.
  - Added `PIXELROOT32_CUSTOM_DISPLAY` macro and factory methods for safe custom driver initialization.
  - Implemented `unique_ptr` ownership transfer for `DrawSurface` instances between `DisplayConfig`, `Renderer`, and `Engine`.
  - Refactored existing drivers to inherit from `BaseDrawSurface` and removed deprecated text rendering methods.
- **Decoupled Multi-Core Audio Architecture**:
  - Moved audio generation and sequencing to **Core 0** (ESP32) and dedicated system threads (Native/PC).
  - Implemented **sample-accurate timing**, replacing frame-based `deltaTime` updates for perfect music and SFX synchronization.
  - Introduced `AudioScheduler` (Native, ESP32, Default) to own audio state, timing, and sequencing logic.
  - Added a lock-free **Single Producer / Single Consumer (SPSC)** `AudioCommandQueue` for thread-safe communication between the game loop and the audio core.
  - **Hardware-Specific Mixer Optimizations**:
    - Added a **non-linear mixer** with soft clipping to prevent digital distortion.
    - Implemented a high-performance **Look-Up Table (LUT)** mixer for no-FPU architectures (e.g., ESP32-C3).
    - Added automatic hardware detection (via `SOC_CPU_HAS_FPU`) to select the optimal mixing strategy.
  - **ESP32 DAC Backend Improvements**:
    - Optimized internal DAC driver with a software-based delivery system for maximum stability.
    - Added **0.7x output scaling** specifically for the **PAM8302A** amplifier to prevent analog saturation.
    - Updated documentation with clear wiring diagrams and hardware limitations.
  - Refactored `AudioEngine` and `MusicPlayer` into "thin clients" that act as command producers.
  - Removed obsolete `update(deltaTime)` methods from audio classes, simplifying the game loop.
  - Achieved full SDL2 parity with ESP32 multi-core behavior through background thread isolation.
- **Documentation & QA**:
  - Updated technical references in `API_REFERENCE.md` and `README.md` for the new directory structure.
  - Added documentation for custom display drivers and new build flags.
  - Verified engine integrity with 260+ test cases across Native and ESP32 environments.

## v0.6.0-dev

- **Independent Resolution Scaling**: Introduced logical/physical resolution decoupling to reduce memory usage and improve performance.
  - New `DisplayConfig` with separate logical and physical dimensions.
  - Added `ResolutionPresets` helper and `EngineConfig.h` for centralized configuration.
  - Optimized scaling using LUTs and IRAM-cached functions for ESP32.
  - Updated SDL2 and TFT_eSPI drivers to support scaling.
  - Updated Scene, UI, and Physics systems to operate on logical resolution.
  - Comprehensive documentation added in `README.md` and `docs/architecture/resolution-scaling.md`.
- **Comprehensive Debug Overlay**: Replaced the basic FPS overlay with a new debug display showing FPS, RAM usage, and estimated CPU load.
  - Metrics update every 16 frames to minimize performance impact.
  - Enabled via the new `PIXELROOT32_ENABLE_DEBUG_OVERLAY` flag (supersedes `PIXELROOT32_ENABLE_FPS_DISPLAY`).
- **Standardized Display Rotation**: Standardized rotation handling and initialization order across all drivers.
  - Standardized rotation input (0-3 index or 90-270 degrees) in `TFT_eSPI_Drawer` and `SDL2_Drawer`.
  - Fixed initialization order in `Renderer` to apply rotation before driver init.
  - Updated `main.cpp` and `main_native.cpp` to use new `PHYSICAL_DISPLAY_*` macros.
  - Removed obsolete `Config.h` dependency from `main.cpp`.
- **ESP32 & Rendering Performance**:
  - Implemented DMA double buffering for block transfers (10-line blocks) to reduce overhead.
  - Added pre-calculated palette LUT to avoid runtime 8bpp to 16bpp conversion.
  - Updated SDL2 driver with proper scaling and VSYNC support.
- **Fixed Position UI Support**: Added support for UI elements that ignore camera scrolling.
  - New `setOffsetBypass()` and `isOffsetBypassEnabled()` methods in `Renderer`.
  - Added `fixedPosition` flag and accessors to `UILayout` base class.
  - `UIVerticalLayout` now bypasses offsets when the `fixedPosition` flag is enabled.

## v0.5.0-dev

- **Generic Tilemap Support (2bpp & 4bpp)**: Refactored `TileMap` into a template `TileMapGeneric` to support different sprite types. Added conditional type aliases (`TileMap2bpp`, `TileMap4bpp`) and corresponding `drawTileMap` overloads. Tilemap rendering now automatically uses the Background palette context. API documentation updated to describe the new generic structure and aliases.
- **Rendering & Scene Performance**:
  - Replaced `ArduinoQueue` with a fixed array for O(1) entity access and sorting.
  - Added viewport culling for entities and tilemaps to skip off-screen elements.
  - Implemented palette caching in tilemap rendering to avoid repeated color resolution.
  - Optimized sprite bit access patterns and added internal sprite drawing methods to reduce code duplication.
- **ESP32 Optimizations**: Applied `IRAM_ATTR` to critical rendering functions (`drawPixel`, `drawSpriteInternal`, `resolveColor`, `drawTileMap`) so they execute from internal RAM on ESP32, bypassing slower flash access for improved performance. Documentation in [architecture/overview.md](docs/architecture/overview.md) and [guide/performance/esp32-performance.md](docs/guide/performance/esp32-performance.md) updated to reflect these optimizations.
- **Optional FPS Overlay**: Introduced build flag `PIXELROOT32_ENABLE_FPS_DISPLAY` to enable an on-screen FPS counter in the top-right corner. FPS is calculated by averaging frame times over a defined interval and updates every 8 frames to reduce CPU load. Refined FPS calculation and initialization for more stable readings.
- **Documentation**: Documented how to override `MAX_LAYERS` and `MAX_ENTITIES` defaults via compiler flags in README.md and [API Reference](docs/api/index.md). `Scene.h` now provides default definitions only when not already defined, and `Scene.cpp` uses the `MAX_LAYERS` constant so user overrides are respected.

## v0.4.1-dev

- **Palette Readability & Alignment**: Reorganized all predefined palettes (`NES`, `GB`, `GBC`, `PICO8`, `PR32`) to align with the `Color.h` enum sequence.
- **Descriptive Color Names**: Added descriptive color names (e.g., "Black", "White", "Navy") as comments next to each hex value in all palette arrays. This improves code readability and helps developers quickly identify colors when working with these predefined palettes.

## v0.4.0-dev

- **UI CheckBox Support**: Introduced the `UICheckBox` element for toggleable states.
  - Added new `UICheckBox` class with checked state management and callback support (`onCheckChanged`).
  - Extended `UIElementType` enum to include the `CHECKBOX` type.
  - Updated all layout containers (`UIGridLayout`, `UIVerticalLayout`, `UIHorizontalLayout`) to support checkbox elements.
- **Improved UI Text Precision**: Refactored `UILabel` and `UIButton` to use `FontManager` for pixel-perfect text dimensions.
  - Replaced manual width calculations with `FontManager::textWidth`.
  - Optimized `UILabel` by removing the dirty flag and implementing immediate dimension recalculation in `setText` and `centerX`.
  - Added a safety fallback to default calculations when no custom font is loaded.
- **Input & Stability**: Fixed button `stateChanged` reset logic in `InputManager` to prevent stale input states from affecting UI interactions.
- **Documentation**: Updated API reference and user manuals to include `UICheckBox` usage and reflect the latest UI behavior.

## v0.3.0-dev

- **Renderer Fix**: Fixed 2bpp/4bpp sprite clipping when camera offset is applied. Clipping now uses finalX/finalY with xOffset/yOffset, preventing the player from disappearing past the viewport width.
- **Dual Palette Mode**: Introduced dual palette mode allowing separate palettes for backgrounds and sprites. Added new methods: `enableDualPaletteMode`, `setBackgroundPalette`, `setSpritePalette`, `setBackgroundCustomPalette`, `setSpriteCustomPalette`, `setDualPalette`, and `setDualCustomPalette`. Updated `resolveColor` to support context-based color resolution for dual palette mode.
- **Native Bitmap Font System**: Implemented a native bitmap font system using 1bpp sprites for consistent text rendering across platforms. Introduced `Font` and `FontManager` classes to manage bitmap fonts and their usage. Updated `Renderer` to support new text rendering methods, allowing for custom fonts and sizes. Added built-in 5x7 font for immediate use.
- **UI Layout System**: Introduced comprehensive UI layout management system:
  - `UIVerticalLayout` for automatic vertical organization with scrolling support (NES-style instant scroll and smooth scrolling options).
  - `UIHorizontalLayout` with scrolling support.
  - `UIGridLayout` with navigation and automatic selection management.
  - `UIAnchorLayout` for fixed-position HUD elements with optimized performance (no reflow).
  - `UIPaddingContainer` and `UIPanel` for enhanced UI organization.
  - Viewport culling and optimized rendering for embedded systems.
- **Core UI System**: Introduced base UI system with `UIElement`, `UIButton`, `UIElementType`, focusability, and layout components.
- **License**: Transitioned project license from GPL-3.0 to MIT for broader compatibility and ease of use.

## v0.2.0-dev

- **Documentation Overhaul**: Added comprehensive Table of Contents, step-by-step SDL2 installation guide for Windows (MSYS2), and critical PlatformIO installation notes.
- **Architecture**: Moved `DrawSurface` implementation handling to the engine core. This removes the need for manual developer implementation and facilitates the integration of future display drivers.
- **Driver Support**: Clarified driver support status (TFT_eSPI & SDL2) and roadmap.

## v0.1.0-dev

- **Initial Public Preview.**
- **Core Architecture**: Scene, Entity, Actor, and PhysicsActor system.
- **Rendering**: 1bpp Sprites, MultiSprite (layered colors), and Tilemap support.
- **Audio**: NES-style sound engine (Pulse, Triangle, Noise channels).
- **Physics**: AABB Collision detection and basic kinematics.
- **Platform Support**: ESP32 (SPI/DMA) and PC (SDL2) targets.
- **Tools**: Added Sprite Compiler python tool.
- **Experimental Build Flags**:
  - `PIXELROOT32_ENABLE_2BPP_SPRITES`: Enables support for 2bpp (4-color) packed sprites.
  - `PIXELROOT32_ENABLE_4BPP_SPRITES`: Enables support for 4bpp (up to 16-color) packed sprites, intended for high-fidelity UI elements or special effects where more colors per sprite are needed.
  - `PIXELROOT32_ENABLE_SCENE_ARENA`: Enables dedicated memory arena for scene management.
