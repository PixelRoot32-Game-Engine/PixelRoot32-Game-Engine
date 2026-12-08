/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */
#pragma once

#if defined(ARDUINO_ARCH_ESP32)
#include <sdkconfig.h>
#endif

// =============================================================================
// Feature Defaults
// =============================================================================
// The following defines enable or disable optional features in the engine.
// By default, all features are enabled.

// -----------------------------------------------------------------------------
// Audio Feature Defaults
// -----------------------------------------------------------------------------
// By default, the audio system is enabled.
#if !defined(PIXELROOT32_ENABLE_AUDIO)
#define PIXELROOT32_ENABLE_AUDIO 1
#endif

// -----------------------------------------------------------------------------
// Physics Feature Defaults
// -----------------------------------------------------------------------------
// By default, the physics system is enabled.
#if !defined(PIXELROOT32_ENABLE_PHYSICS)
#define PIXELROOT32_ENABLE_PHYSICS 1
#endif

// -----------------------------------------------------------------------------
// UI System Feature Defaults
// -----------------------------------------------------------------------------
// By default, the UI system is enabled.
#if !defined(PIXELROOT32_ENABLE_UI_SYSTEM)
#define PIXELROOT32_ENABLE_UI_SYSTEM 1
#endif

// -----------------------------------------------------------------------------
// Particle System Feature Defaults
// -----------------------------------------------------------------------------   
// By default, the particle system is enabled.
#if !defined(PIXELROOT32_ENABLE_PARTICLES)
#define PIXELROOT32_ENABLE_PARTICLES 1
#endif

// -----------------------------------------------------------------------------
// Camera Effects Feature Defaults
// -----------------------------------------------------------------------------
// By default, the camera effects system is enabled.
#if !defined(PIXELROOT32_ENABLE_CAMERA_EFFECTS)
#define PIXELROOT32_ENABLE_CAMERA_EFFECTS 1
#endif

// -----------------------------------------------------------------------------
// Scene Transition Effects Feature Defaults
// -----------------------------------------------------------------------------
// By default, scene transition effects (fade, iris) are enabled.
#if !defined(PIXELROOT32_ENABLE_SCENE_TRANSITIONS)
#define PIXELROOT32_ENABLE_SCENE_TRANSITIONS 1
#endif

// -----------------------------------------------------------------------------
// Static tilemap framebuffer cache (4bpp direct sprite buffer path)
// -----------------------------------------------------------------------------
// When enabled, StaticTilemapLayerCache can snapshot the logical 8bpp framebuffer
// after drawing “static” layers and restore it on subsequent frames until the
// camera moves or the cache is invalidated. Set to 0 per env to force the
// full-draw fallback on low-RAM targets or when profiling without the fast path.
#if !defined(PIXELROOT32_ENABLE_STATIC_TILEMAP_FB_CACHE)
#define PIXELROOT32_ENABLE_STATIC_TILEMAP_FB_CACHE 1
#endif

// -----------------------------------------------------------------------------
// Static layer snapshot (projection-agnostic framebuffer cache)
// -----------------------------------------------------------------------------
// The same snapshot idea as PIXELROOT32_ENABLE_STATIC_TILEMAP_FB_CACHE above,
// with the tilemap taken out of it: StaticLayerSnapshot caches whatever the
// game DREW, not a TileMap4bpp it re-draws itself. That is the difference that
// matters for an isometric or oblique room, whose floor is drawn sprite-per-cell
// by default because drawTileMap() assumes axis-aligned cells and cannot
// express a diamond unless given a projection
// (PIXELROOT32_ENABLE_TILEMAP_PROJECTION, default 0).
//
// Defaults to 0, unlike the tilemap cache: the snapshot costs one full logical
// framebuffer of heap (57,600 B at 240x240), which is a real bite out of ESP32
// DRAM, and only a game that knows its static layers hold still can say the
// trade is worth it. Games that never allocate one pay nothing either way -
// with -ffunction-sections/--gc-sections the class links out entirely.
#if !defined(PIXELROOT32_ENABLE_STATIC_LAYER_SNAPSHOT)
#define PIXELROOT32_ENABLE_STATIC_LAYER_SNAPSHOT 0
#endif

// -----------------------------------------------------------------------------
// Per-frame render telemetry (off by default)
// -----------------------------------------------------------------------------
// include/core/RenderTelemetry.h collects one record per frame (update, draw,
// the clear inside draw, present, the driver's bus stages and the dirty
// coverage) and hands it to a sink the application installs. It exists so a
// harness can print its own row with every piece aligned to the same frame,
// which the engine's own one-second averages cannot do: they split their
// windows on their own millis() boundary and log one stage at a time.
//
// Default 0. Every call site is behind this flag, so a build that does not ask
// for it never references the module, and -ffunction-sections/--gc-sections
// drops it: no RAM, no flash, no per-frame work. With the flag on, Engine reuses
// the profiler's four micros() marks instead of taking its own.
#if !defined(PIXELROOT32_ENABLE_RENDER_TELEMETRY)
#define PIXELROOT32_ENABLE_RENDER_TELEMETRY 0
#endif

// -----------------------------------------------------------------------------
// Pixel counter (debug)
// -----------------------------------------------------------------------------
// Counts source pixels decoded and pixels actually written by every blit path
// (1bpp/2bpp/4bpp sprites and tilemaps). It exists to decide whether clamping
// the span once per sprite (P6) or skipping interior transparent runs (P7)
// removes enough work to be worth the change; it is a measurement tool, not a
// runtime feature.
//
// Default 0. With the flag off every hook is an empty inline function and no
// storage exists, so the blit loops compile byte-for-byte as before.
#if !defined(PIXELROOT32_ENABLE_PIXEL_COUNTER)
#define PIXELROOT32_ENABLE_PIXEL_COUNTER 0
#endif

// -----------------------------------------------------------------------------
// Scrolling layer snapshot (static background cache that survives a scroll)
// -----------------------------------------------------------------------------
// StaticLayerSnapshot caches the framebuffer and has to be invalidated on any
// camera move. ScrollingLayerSnapshot caches the view plus a margin per axis, so
// a pixel-scrolling room keeps its static background between redraws.
//
// Defaults to 0 for the same reason the snapshot above does, only more so: the
// buffer is (view + 2 * margin) per axis, i.e. LARGER than a framebuffer. At
// 128x128 with the recommended margin of 16 it is 25,600 B against 16,384 B, and
// the classic ESP32 at 320x240 cannot allocate it at all -- there the
// allocation fails and the scene keeps drawing every frame.
//
// This flag is feature INCLUSION only. Buffer sizes are decided where they are
// reserved (Scene::init), never here: a build-wide size would tie every scene's
// DRAM to one number. Games that never allocate one pay nothing either way: the
// implementation is compiled out of the translation unit when the flag is off.
#if !defined(PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT)
#define PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT 0
#endif

// -----------------------------------------------------------------------------
// Gameplay Framework Feature Defaults
// -----------------------------------------------------------------------------
// By default, the gameplay framework capabilities are disabled. No existing
// example uses them, so games that do not opt in pay zero RAM/flash cost.
#if !defined(PIXELROOT32_ENABLE_GAMEPLAY_EVENTS)
#define PIXELROOT32_ENABLE_GAMEPLAY_EVENTS 0
#endif

#if !defined(PIXELROOT32_ENABLE_INTERACTION_TRIGGERS)
#define PIXELROOT32_ENABLE_INTERACTION_TRIGGERS 0
#endif

#if !defined(PIXELROOT32_ENABLE_SPATIAL_QUERY)
#define PIXELROOT32_ENABLE_SPATIAL_QUERY 0
#endif

#if !defined(PIXELROOT32_ENABLE_DEPTH_SORT)
#define PIXELROOT32_ENABLE_DEPTH_SORT 0
#endif

#if !defined(PIXELROOT32_ENABLE_GAMEPLAY_STATE_MACHINE)
#define PIXELROOT32_ENABLE_GAMEPLAY_STATE_MACHINE 0
#endif

#if !defined(PIXELROOT32_ENABLE_GAMEPLAY_OBJECT_POOL)
#define PIXELROOT32_ENABLE_GAMEPLAY_OBJECT_POOL 0
#endif

#if !defined(PIXELROOT32_ENABLE_GAMEPLAY_GRID_SPACE)
#define PIXELROOT32_ENABLE_GAMEPLAY_GRID_SPACE 0
#endif

#if !defined(PIXELROOT32_ENABLE_GAMEPLAY_ROOM)
#define PIXELROOT32_ENABLE_GAMEPLAY_ROOM 0
#endif

#if !defined(PIXELROOT32_ENABLE_CAMERA_TWEEN)
#define PIXELROOT32_ENABLE_CAMERA_TWEEN 0
#endif

#ifdef PIXELROOT32_ENABLE_GAMEPLAY_PROJECTION
#error "PIXELROOT32_ENABLE_GAMEPLAY_PROJECTION was renamed to PIXELROOT32_ENABLE_PROJECTION."
#endif

#if !defined(PIXELROOT32_ENABLE_PROJECTION)
#define PIXELROOT32_ENABLE_PROJECTION 0
#endif

#if !defined(PIXELROOT32_ENABLE_TILEMAP_PROJECTION)
#define PIXELROOT32_ENABLE_TILEMAP_PROJECTION 0
#endif

// -----------------------------------------------------------------------------
// Dialog Feature Default
// -----------------------------------------------------------------------------
// Gates gameplay/DialogRunner.h, gameplay/DialogTypes.h AND graphics/DialogBox.h.
// The flag is bare -- no GAMEPLAY_ infix -- precisely because it spans two
// top-level directories, the same reason PIXELROOT32_ENABLE_GAMEPLAY_PROJECTION
// was renamed to PIXELROOT32_ENABLE_PROJECTION above.
#if !defined(PIXELROOT32_ENABLE_DIALOG)
#define PIXELROOT32_ENABLE_DIALOG 0
#endif

// -----------------------------------------------------------------------------
// Font Latin-1 Supplement Feature Default
// -----------------------------------------------------------------------------
// When enabled, FontManager/Font5x7 carry an accented Latin-1 glyph block
// (0xA0-0xFF) alongside the base ASCII table. Default 0: the UTF-8 decode in
// FontManager::nextGlyph is unconditional either way, so disabling this only
// removes the glyph data and renders those codepoints as blank cells.
#if !defined(PIXELROOT32_ENABLE_FONT_LATIN1)
#define PIXELROOT32_ENABLE_FONT_LATIN1 0
#endif

// No dependency guard is declared for the state machine, the object pool, the
// grid space helper or the projection helper: unlike interaction triggers and
// spatial queries, none of them includes any physics-gated header, so all four
// are usable with PIXELROOT32_ENABLE_PHYSICS=0 and are independent of each
// other. Tilemap projection is not part of this group: it is guarded below,
// below the interaction-triggers/spatial-query guard, because unlike these
// four it genuinely cannot compile without its own dependency.
//
// The projection helper is the strictest case: include/math/Projection.h
// includes nothing but this file, because every one of its functions is pure
// int arithmetic. include/gameplay/Projection.h forwards to it via
// using-declarations, so gameplay:: callers keep compiling unchanged. In
// particular the capability does NOT depend on
// PIXELROOT32_ENABLE_GAMEPLAY_GRID_SPACE — a game may project without ever
// declaring a GridSpec. The single place the two capabilities meet is the
// ProjectionSpec overload of interpolatedWorld(), which lives in
// include/gameplay/GridMotion.h and is guarded on both flags there.

// Interaction triggers and spatial queries are built on top of CollisionSystem
// and SpatialGrid, which only exist when physics is enabled (see
// include/core/Scene.h:213-216). Fail the build loudly instead of silently
// disabling the flag.
#if (PIXELROOT32_ENABLE_INTERACTION_TRIGGERS || PIXELROOT32_ENABLE_SPATIAL_QUERY) && !PIXELROOT32_ENABLE_PHYSICS
#error "PIXELROOT32_ENABLE_INTERACTION_TRIGGERS and PIXELROOT32_ENABLE_SPATIAL_QUERY require PIXELROOT32_ENABLE_PHYSICS=1 (CollisionSystem and SpatialGrid only exist when physics is enabled)"
#endif

// Tilemap projection places cells through math::ProjectionSpec
// (include/math/Projection.h), which only exists when PIXELROOT32_ENABLE_PROJECTION
// is on. Fail the build loudly instead of silently disabling the flag.
#if PIXELROOT32_ENABLE_TILEMAP_PROJECTION && !PIXELROOT32_ENABLE_PROJECTION
#error "PIXELROOT32_ENABLE_TILEMAP_PROJECTION requires PIXELROOT32_ENABLE_PROJECTION=1 (math::ProjectionSpec only exists when projection is enabled)"
#endif

// -----------------------------------------------------------------------------
// Networking Feature Defaults (optional ESP-NOW peer-to-peer module)
// -----------------------------------------------------------------------------
// Networking is off by default, unlike audio and physics: it pulls the Wi-Fi
// stack into the image, reserves static RAM for its queues, and only targets
// that actually have a transport can run it. A game opts in with
// -D PIXELROOT32_ENABLE_NETWORKING=1 and pays nothing otherwise (no symbols,
// no Engine bytes, no Scene vtable change).

/**
 * @def PIXELROOT32_ENABLE_NETWORKING
 * @brief Compiles the `pixelroot32::networking` module.
 *
 * Default 0. When 0 the module contributes no symbols, so existing games keep
 * their binary size and behavior unchanged.
 */
#ifndef PIXELROOT32_ENABLE_NETWORKING
#define PIXELROOT32_ENABLE_NETWORKING 0
#endif

/**
 * @def PIXELROOT32_NET_MAX_PEERS
 * @brief Peer table capacity.
 *
 * Each slot costs static RAM for the whole session lifetime, so the default
 * stays small (4) while the ESP-NOW hardware ceiling is 20.
 */
#ifndef PIXELROOT32_NET_MAX_PEERS
#define PIXELROOT32_NET_MAX_PEERS 4
#endif

/**
 * @def PIXELROOT32_NET_MAX_PAYLOAD
 * @brief Application payload bytes per message, excluding the protocol header.
 *
 * Kept at 64 by default because the ESP-NOW frame limit is 250 bytes total and
 * larger payloads raise the RAM cost of every queue entry linearly.
 */
#ifndef PIXELROOT32_NET_MAX_PAYLOAD
#define PIXELROOT32_NET_MAX_PAYLOAD 64
#endif

/**
 * @def PIXELROOT32_NET_RX_QUEUE_CAPACITY
 * @brief Number of received events buffered before dispatch to the scene.
 *
 * Must be a power of two >= 2 so the ring buffer can use mask indexing.
 */
#ifndef PIXELROOT32_NET_RX_QUEUE_CAPACITY
#define PIXELROOT32_NET_RX_QUEUE_CAPACITY 8
#endif

/**
 * @def PIXELROOT32_NET_TX_QUEUE_CAPACITY
 * @brief Number of reliable messages that may be awaiting an ACK.
 *
 * Must be a power of two >= 2 so the ring buffer can use mask indexing.
 */
#ifndef PIXELROOT32_NET_TX_QUEUE_CAPACITY
#define PIXELROOT32_NET_TX_QUEUE_CAPACITY 8
#endif

/**
 * @def PIXELROOT32_NET_ACK_TIMEOUT_MS
 * @brief Delay before retransmitting an unacknowledged reliable message.
 *
 * 20 ms keeps a retry inside the frame budget on a shared channel while still
 * leaving room for 3 retries inside a 60 ms stall.
 */
#ifndef PIXELROOT32_NET_ACK_TIMEOUT_MS
#define PIXELROOT32_NET_ACK_TIMEOUT_MS 20
#endif

/**
 * @def PIXELROOT32_NET_MAX_RETRIES
 * @brief Retransmissions attempted before a reliable send gives up.
 *
 * Gives up after maxRetries attempts and reports the failure to the game
 * instead of blocking the loop.
 */
#ifndef PIXELROOT32_NET_MAX_RETRIES
#define PIXELROOT32_NET_MAX_RETRIES 3
#endif

/**
 * @def PIXELROOT32_NET_PEER_TIMEOUT_MS
 * @brief Silence after which a peer is considered offline.
 *
 * Three HELLO intervals, so a single lost discovery broadcast does not mark a
 * live peer offline.
 */
#ifndef PIXELROOT32_NET_PEER_TIMEOUT_MS
#define PIXELROOT32_NET_PEER_TIMEOUT_MS 3000
#endif

/**
 * @def PIXELROOT32_NET_HELLO_INTERVAL_MS
 * @brief Period of the discovery HELLO broadcast.
 *
 * One second is fast enough for a game to find its peer without eating the
 * channel that carries gameplay messages.
 */
#ifndef PIXELROOT32_NET_HELLO_INTERVAL_MS
#define PIXELROOT32_NET_HELLO_INTERVAL_MS 1000
#endif

/**
 * @def PIXELROOT32_NET_PROTOCOL_VERSION
 * @brief Wire protocol version carried in every frame.
 *
 * Bumped when the frame layout changes so mismatched peers can reject traffic
 * instead of misparsing it.
 */
#ifndef PIXELROOT32_NET_PROTOCOL_VERSION
#define PIXELROOT32_NET_PROTOCOL_VERSION 1
#endif

/**
 * @def PIXELROOT32_NET_HEADER_SIZE
 * @brief Bytes of protocol header preceding every payload.
 *
 * Part of the public contract because the application ceiling is
 * ESP-NOW's 250-byte frame limit minus this header.
 */
#ifndef PIXELROOT32_NET_HEADER_SIZE
#define PIXELROOT32_NET_HEADER_SIZE 16
#endif

// Only ESP32 (real ESP-NOW) and native (in-process loopback) provide a
// transport. Fail the build loudly instead of silently producing a module that
// has nothing to send on.
#if PIXELROOT32_ENABLE_NETWORKING && !defined(ESP32) && !defined(PLATFORM_NATIVE)
#error "PIXELROOT32_ENABLE_NETWORKING=1 is only supported on ESP32 and native targets (no networking transport exists for this target)"
#endif

// -----------------------------------------------------------------------------
// Persistence Feature Defaults (optional settings/save-slot storage module)
// -----------------------------------------------------------------------------
// Persistence is off by default: most games never store anything, and the ones
// that do choose their medium explicitly. A game opts in with
// -D PIXELROOT32_ENABLE_PERSISTENCE=1 and pays nothing otherwise (no symbols,
// no Engine bytes, no Scene vtable change). Capacities are template parameters
// or constructor arguments, so there are no limit macros to tune here.

/**
 * @def PIXELROOT32_ENABLE_PERSISTENCE
 * @brief Compiles the `pixelroot32::persistence` module.
 *
 * Default 0. When 0 the module contributes no symbols, so existing games keep
 * their binary size and behavior unchanged.
 */
#ifndef PIXELROOT32_ENABLE_PERSISTENCE
#define PIXELROOT32_ENABLE_PERSISTENCE 0
#endif

/**
 * @def PIXELROOT32_ENABLE_SD_STORAGE
 * @brief Compiles the microSD (FAT) storage adapter.
 *
 * Default 0. Requires PIXELROOT32_ENABLE_PERSISTENCE=1 and the ESP32 target,
 * because the adapter mounts a card through the Arduino `SD` library on real
 * hardware; it is a build error to ask for it anywhere else. When 0 the
 * adapter contributes no symbols, so games that never touch a card keep their
 * binary size and behavior unchanged.
 */
#ifndef PIXELROOT32_ENABLE_SD_STORAGE
#define PIXELROOT32_ENABLE_SD_STORAGE 0
#endif

// An SD adapter without the persistence module has nothing to plug into, and
// without an ESP32 there is no SD/FAT driver: fail the build loudly instead of
// silently compiling a backend that cannot work.
#if PIXELROOT32_ENABLE_SD_STORAGE && (!PIXELROOT32_ENABLE_PERSISTENCE || !defined(ESP32))
#error "PIXELROOT32_ENABLE_SD_STORAGE=1 requires PIXELROOT32_ENABLE_PERSISTENCE=1 and the ESP32 target"
#endif

// =============================================================================
// Target-dependent feature defaults
// =============================================================================
// This header is the single place for defaults that depend on the build target
// (classic ESP32, ESP32-S3, native, etc.). Optional drivers/backends that are
// only available on certain targets get their enable defines set here by default.

// -----------------------------------------------------------------------------
// Core Affinity Defaults
// -----------------------------------------------------------------------------
// Default core for audio processing tasks (pinned to Core 0 by default on ESP32)
#ifndef PR32_DEFAULT_AUDIO_CORE
#define PR32_DEFAULT_AUDIO_CORE 0
#endif

// Default core for the main engine loop (pinned to Core 1 by default on ESP32)
#ifndef PR32_DEFAULT_MAIN_CORE
#define PR32_DEFAULT_MAIN_CORE 1
#endif

// -----------------------------------------------------------------------------
// Display Driver Selection
// -----------------------------------------------------------------------------
// Support for multiple display drivers. TFT_eSPI is the default for ESP32.
// U8G2 support can be enabled via PIXELROOT32_USE_U8G2.
#if defined(ARDUINO_ARCH_ESP32)
    #if defined(PIXELROOT32_USE_U8G2)
        // U8G2 active, we usually disable TFT_eSPI to save space
        #define PIXELROOT32_USE_U8G2_DRIVER 1
    #else
        #ifndef PIXELROOT32_NO_TFT_ESPI
            #define PIXELROOT32_USE_TFT_ESPI_DRIVER 1
        #endif
    #endif
#endif

// -----------------------------------------------------------------------------
// TFT_eSPI present path (DMA line batches)
// -----------------------------------------------------------------------------
// Rows of RGB565 assembled per CPU step before pushPixelsDMA. Larger = fewer
// DMA transactions, more internal RAM per line buffer. Override per board.
#if defined(PIXELROOT32_USE_TFT_ESPI_DRIVER)
#if !defined(PIXELROOT32_TFT_ESPI_LINES_PER_BLOCK)
#define PIXELROOT32_TFT_ESPI_LINES_PER_BLOCK 60
#endif
#if !defined(PIXELROOT32_TFT_ESPI_LINES_PER_BLOCK_FALLBACK)
#define PIXELROOT32_TFT_ESPI_LINES_PER_BLOCK_FALLBACK 30
#endif

// 12-bit (RGB444) colour on the wire. Off by default.
//
// The display SPI clock is capped at 40 MHz by hardware, so a full-frame push
// is bus bound: 240x240 RGB565 is 115,200 bytes = 23.04 ms = a 43.4 FPS
// ceiling. The framebuffer is 8bpp RGB332, so a frame carries at most 256
// distinct colours and all of them survive RGB444 without a collision (see
// include/graphics/Rgb444.h). Sending 12 bits instead of 16 removes 25% of the
// bus time (17.28 ms = 57.9 FPS) and shrinks each DMA line buffer by 25%.
//
// Set to 1 per board once the panel is known to accept MIPI DCS COLMOD 0x03.
// The driver silently keeps RGB565 when the physical width is not a multiple
// of 4, because the packed stream would then not end on a whole 16-bit DMA
// word for every block.
#if !defined(PIXELROOT32_TFT_12BIT_COLOR)
#define PIXELROOT32_TFT_12BIT_COLOR 0
#endif
#endif

// -----------------------------------------------------------------------------
// Audio Backend Selection
// -----------------------------------------------------------------------------

// ESP32 DAC audio backend (classic ESP32 only)
// Internal DAC (GPIO 25/26) exists only on classic ESP32.
// NOT available on: ESP32-S3, ESP32-C3, ESP32-S2, ESP32-C6
// Override: -D PIXELROOT32_NO_DAC_AUDIO to disable on classic ESP32.
//
// The backend pushes samples through the legacy I2S built-in-DAC mode, which
// ESP-IDF 6 removed (Arduino core 4.0.0). Core 3.x still ships the deprecated
// header and keeps the backend. On cores that no longer ship `driver/i2s.h` it stays off
// until it is ported to `driver/dac_continuous.h`; defining
// PIXELROOT32_USE_DAC_AUDIO by hand there is a compile error in the header.
#if defined(ARDUINO_ARCH_ESP32) && defined(CONFIG_IDF_TARGET_ESP32) \
    && !defined(PIXELROOT32_NO_DAC_AUDIO) && __has_include(<driver/i2s.h>)
#define PIXELROOT32_USE_DAC_AUDIO 1
#endif

// ESP32 I2S audio backend (Available on most ESP32 variants)
// Available on: ESP32 Classic, ESP32-S3, ESP32-C3, ESP32-S2, ESP32-C6
// Override: -D PIXELROOT32_NO_I2S_AUDIO to disable.

// =============================================================================
// Platform-Specific Notes
// =============================================================================
// FPU (Floating Point Unit) Availability:
// - Available: ESP32 Classic, ESP32-S3, Native platforms
// - Not Available: ESP32-C3, ESP32-S2, ESP32-C6 (uses Fixed16 automatically)
//
// When FPU is not available, the engine automatically uses Fixed16 math
// instead of float for the Scalar type, providing ~30% performance improvement
// over software floating-point emulation.
#if defined(ARDUINO_ARCH_ESP32) && !defined(PIXELROOT32_NO_I2S_AUDIO)
#define PIXELROOT32_USE_I2S_AUDIO 1
#endif