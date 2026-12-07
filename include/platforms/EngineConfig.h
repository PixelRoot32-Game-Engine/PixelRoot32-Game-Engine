/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */
#pragma once

#include "platforms/PlatformDefaults.h"
#include "core/Log.h"

/**
 * @file EngineConfig.h
 * @brief Archivo maestro de configuración en tiempo de compilación para PixelRoot32.
 * 
 * Define límites de hardware, banderas de depuración, resolución de pantalla
 * y capacidades del motor. La mayoría de los valores pueden ser sobrescritos
 * inyectando macros desde el sistema de construcción.
 */

// =============================================================================
// Logging (must be defined before including Log.h)
// =============================================================================
/**
 * @def PIXELROOT32_DEBUG_MODE
 * @brief Enables engine logging.
 * 
 * When defined, log() calls print to the platform output. 
 * If not defined, log() is a no-op.
 */
// #define PIXELROOT32_DEBUG_MODE

#ifdef PLATFORM_NATIVE
    #include "platforms/mock/MockArduino.h"
#else
    #include <Arduino.h>
#endif

// =============================================================================
// Physical Display Configuration (Hardware)
// =============================================================================
/** @brief Actual hardware display width resolution. */
#ifndef PHYSICAL_DISPLAY_WIDTH
#define PHYSICAL_DISPLAY_WIDTH  240
#endif

/** @brief Actual hardware display height resolution. */
#ifndef PHYSICAL_DISPLAY_HEIGHT
#define PHYSICAL_DISPLAY_HEIGHT 240
#endif

// =============================================================================
// Logical Resolution Configuration (Rendering)
// =============================================================================
/**
 * @def LOGICAL_WIDTH
 * @brief Internal rendering logic width.
 * 
 * The engine will scale from logical to physical resolution automatically.
 * Recommended presets for ESP32:
 * - 128x128 (Best performance, 72% memory savings)
 * - 160x160 (Balanced, 44% memory savings)
 * - 240x240 (Full resolution)
 */
#ifndef LOGICAL_WIDTH
#define LOGICAL_WIDTH  PHYSICAL_DISPLAY_WIDTH
#endif

/** @brief Internal rendering logic height. */
#ifndef LOGICAL_HEIGHT
#define LOGICAL_HEIGHT PHYSICAL_DISPLAY_HEIGHT
#endif

// =============================================================================
// Display Settings
// =============================================================================
#ifndef DISPLAY_ROTATION
#define DISPLAY_ROTATION 0
#endif

#ifndef X_OFF_SET
#define X_OFF_SET 0
#endif

#ifndef Y_OFF_SET
#define Y_OFF_SET 0
#endif

// =============================================================================
// Deprecated Macros (for backward compatibility)
// =============================================================================
/** @brief Deprecated. Use LOGICAL_WIDTH/HEIGHT. */
#define DISPLAY_WIDTH  LOGICAL_WIDTH
#define DISPLAY_HEIGHT LOGICAL_HEIGHT

// =============================================================================
// Input Systems
// =============================================================================

/**
 * @def PIXELROOT32_ENABLE_TOUCH
 * @brief Enable touch input system.
 * 
 * Engine processes touch events automatically and sends them to the current scene.
 */
#ifndef PIXELROOT32_ENABLE_TOUCH
#define PIXELROOT32_ENABLE_TOUCH 0
#endif

// =============================================================================
// Debug & Profiling
// =============================================================================
/** @brief Enable performance profiling in Serial monitor. */
// #define PIXELROOT32_ENABLE_PROFILING
// #define PIXELROOT32_ENABLE_DIRTY_REGION_PROFILING 

#ifndef PIXELROOT32_PROFILE_BEGIN
#define PIXELROOT32_PROFILE_BEGIN(name) (void)0
#endif
#ifndef PIXELROOT32_PROFILE_END
#define PIXELROOT32_PROFILE_END(name) (void)0
#endif

/** @brief Enable a discrete debug overlay with FPS, RAM and CPU metrics. */
// #define PIXELROOT32_ENABLE_DEBUG_OVERLAY

// =============================================================================
// Scene Limits
// =============================================================================
#ifndef MAX_SCENES
    #define MAX_SCENES 8
#endif

#ifndef MAX_LAYERS
    #define MAX_LAYERS 4
#endif
#ifndef MAX_ENTITIES
    #define MAX_ENTITIES 64
#endif

/** @brief Compile-time toggle for dirty-cell regions (`DirtyGrid`): selective framebuffer clear and dynamic tilemap marking.
 *  Define to `1` before including EngineConfig / build with `-D PIXELROOT32_ENABLE_DIRTY_REGIONS=1`.
 *  When `0` (default): `Renderer::beginFrame` always performs a full clear; no dirty grid allocation in `Renderer::init`;
 *  `pixelroot32::platforms::config::EnableDirtyRegions` is `false`.
 */
#ifndef PIXELROOT32_ENABLE_DIRTY_REGIONS
#define PIXELROOT32_ENABLE_DIRTY_REGIONS 0
#endif

/**
 *  Partial present (row bands) on top of the dirty grid.
 *
 *  When on and `PIXELROOT32_ENABLE_DIRTY_REGIONS` is also on, `Renderer`
 *  presents only the rows the frame touched instead of the whole window. The
 *  panel's SPI transfer is what caps the frame rate on the boards measured
 *  (83-98% of a frame), and a typical game frame touches 4-25% of the height,
 *  so this is the only change that raises the ceiling instead of trimming CPU.
 *
 *  Off by default: a cell is only sent when the frame marked it, so a scene that
 *  writes to the framebuffer outside the renderer (or a driver without row
 *  addressing) needs the full-frame path. Turn it on per game once its scenes
 *  draw through the renderer.
 */
#ifndef PIXELROOT32_ENABLE_PARTIAL_PRESENT
#define PIXELROOT32_ENABLE_PARTIAL_PRESENT 0
#endif

/** @brief When `1` and `PIXELROOT32_DEBUG_MODE` is defined, `Renderer::beginFrame` may log dirty-region stats (serial cost). */
#ifndef PIXELROOT32_ENABLE_DIRTY_REGION_PROFILING
#define PIXELROOT32_ENABLE_DIRTY_REGION_PROFILING 0
#endif

// =============================================================================
// Tile Animation Limits
// =============================================================================
#ifndef MAX_TILESET_SIZE
    #define MAX_TILESET_SIZE 256
#endif

// =============================================================================
// Dialog Limits
// =============================================================================
#ifndef PIXELROOT32_DIALOG_MAX_CHOICES
    #define PIXELROOT32_DIALOG_MAX_CHOICES 4
#endif

#ifndef PIXELROOT32_DIALOG_MAX_WRAPPED_LINES
    #define PIXELROOT32_DIALOG_MAX_WRAPPED_LINES 4
#endif

// =============================================================================
// Palette Limits
// =============================================================================

/** Number of background palette slots for multi-palette tilemaps (2bpp/4bpp).
 *  Each tilemap cell can select a slot 0..(MAX_BACKGROUND_PALETTE_SLOTS-1) via paletteIndices.
 *  Override before including this header to change the slot count (e.g. -DMAX_BACKGROUND_PALETTE_SLOTS=4). */
#ifndef MAX_BACKGROUND_PALETTE_SLOTS
    #define MAX_BACKGROUND_PALETTE_SLOTS 8
#endif

/** Number of sprite palette slots for multi-palette sprites (2bpp/4bpp).
 *  Each sprite draw call can select a slot 0..(MAX_SPRITE_PALETTE_SLOTS-1) via paletteSlot parameter.
 *  Override before including this header to change the slot count (e.g. -DMAX_SPRITE_PALETTE_SLOTS=4). */
#ifndef MAX_SPRITE_PALETTE_SLOTS
    #define MAX_SPRITE_PALETTE_SLOTS 8
#endif

#ifndef SPATIAL_GRID_CELL_SIZE
    #define SPATIAL_GRID_CELL_SIZE 32
#endif

#ifndef SPATIAL_GRID_MAX_ENTITIES_PER_CELL
    #define SPATIAL_GRID_MAX_ENTITIES_PER_CELL 24
#endif

#ifndef SPATIAL_GRID_MAX_STATIC_PER_CELL
    #define SPATIAL_GRID_MAX_STATIC_PER_CELL 12
#endif

#ifndef SPATIAL_GRID_MAX_DYNAMIC_PER_CELL
    #define SPATIAL_GRID_MAX_DYNAMIC_PER_CELL 12
#endif

#ifndef PHYSICS_MAX_ENTITIES
    #define PHYSICS_MAX_ENTITIES 64
#endif

#ifndef PHYSICS_MAX_CONTACTS
    #define PHYSICS_MAX_CONTACTS 128
#endif

#ifndef PHYSICS_MAX_PAIRS
    #define PHYSICS_MAX_PAIRS 128
#endif

#ifndef PHYSICS_MAX_CANDIDATES_PER_BODY
    #define PHYSICS_MAX_CANDIDATES_PER_BODY 64
#endif

#ifndef PHYSICS_BIAS
    #define PHYSICS_BIAS 0.2f
#endif

#ifndef PHYSICS_SLOP
    #define PHYSICS_SLOP 0.02f
#endif

#ifndef PHYSICS_REST_THRESHOLD
    #define PHYSICS_REST_THRESHOLD 0.0f
#endif

#ifndef GAMEPLAY_EVENT_QUEUE_CAPACITY
    #define GAMEPLAY_EVENT_QUEUE_CAPACITY 32
#endif

#ifndef GAMEPLAY_MAX_INTERACTIVE_ACTORS
    #define GAMEPLAY_MAX_INTERACTIVE_ACTORS 16
#endif

#ifndef SPATIAL_QUERY_MAX_RADIUS
    #define SPATIAL_QUERY_MAX_RADIUS 128
#endif

#ifndef PIXELROOT32_VELOCITY_ITERATIONS
    #define PIXELROOT32_VELOCITY_ITERATIONS 2
#endif

// Deprecated alias for backward compatibility
#define PHYSICS_RELAXATION_ITERATIONS PIXELROOT32_VELOCITY_ITERATIONS

// =============================================================================
// Hardware Capabilities
// =============================================================================

#if defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32P4)
    // ESP32 (Xtensa LX6), ESP32-S3 (Xtensa LX7), ESP32-P4 (RISC-V with FPU) have hardware FPU
    #define PR32_HAS_FPU_MACRO 1
#elif defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32C2) || defined(CONFIG_IDF_TARGET_ESP32C6) || defined(CONFIG_IDF_TARGET_ESP32S2)
    // ESP32-C series (RISC-V) and S2 lack FPU
    #undef PR32_HAS_FPU_MACRO
#else
    // Default fallback (e.g. desktop/native build usually has FPU)
    #define PR32_HAS_FPU_MACRO 1
#endif

// Allow manual override for testing/benchmarking
#if defined(PR32_FORCE_FIXED)
    #undef PR32_HAS_FPU_MACRO
#endif

/**
 * @namespace pixelroot32::platforms::config
 * @brief Type-safe exposure of engine configuration macros.
 * 
 * Contains constexpr versions of the engine limits and features,
 * recommended for use in C++ code instead of direct macros.
 */
namespace pixelroot32::platforms::config {
    // ... existing configs ...

    // Hardware Capabilities
    #if defined(PR32_HAS_FPU_MACRO)

    /** @brief Type-safe access to HasFPU configuration. */
    inline constexpr bool HasFPU = true;
    #else

    /** @brief Type-safe access to HasFPU configuration. */
    inline constexpr bool HasFPU = false;
    #endif

    // Physical Display

    /** @brief Type-safe access to PhysicalDisplayWidth configuration. */
    inline constexpr int PhysicalDisplayWidth = PHYSICAL_DISPLAY_WIDTH;

    /** @brief Type-safe access to PhysicalDisplayHeight configuration. */
    inline constexpr int PhysicalDisplayHeight = PHYSICAL_DISPLAY_HEIGHT;

    // Logical Display

    /** @brief Type-safe access to LogicalWidth configuration. */
    inline constexpr int LogicalWidth = LOGICAL_WIDTH;

    /** @brief Type-safe access to LogicalHeight configuration. */
    inline constexpr int LogicalHeight = LOGICAL_HEIGHT;

    /** @brief Type-safe access to DisplayRotation configuration. */
    inline constexpr int DisplayRotation = DISPLAY_ROTATION;

    /** @brief Type-safe access to XOffset configuration. */
    inline constexpr int XOffset = X_OFF_SET;

    /** @brief Type-safe access to YOffset configuration. */
    inline constexpr int YOffset = Y_OFF_SET;

    // Tile Animation

    /** @brief Type-safe access to MaxTilesetSize configuration. */
    inline constexpr uint16_t MaxTilesetSize = MAX_TILESET_SIZE;

    // Scene Limits

    /** @brief Type-safe access to MaxScenes configuration. */
    inline constexpr int MaxScenes = MAX_SCENES;

    /** @brief Type-safe access to MaxLayers configuration. */
    inline constexpr int MaxLayers = MAX_LAYERS;

    /** @brief Type-safe access to MaxEntities configuration. */
    inline constexpr int MaxEntities = MAX_ENTITIES;

    /** @brief Type-safe access to kMaxBackgroundPaletteSlots configuration. */
    inline constexpr int kMaxBackgroundPaletteSlots = MAX_BACKGROUND_PALETTE_SLOTS;

    /** @brief Type-safe access to kMaxSpritePaletteSlots configuration. */
    inline constexpr int kMaxSpritePaletteSlots = MAX_SPRITE_PALETTE_SLOTS;

    // Spatial Grid

    /** @brief Type-safe access to SpatialGridCellSize configuration. */
    inline constexpr int SpatialGridCellSize = SPATIAL_GRID_CELL_SIZE;

    /** @brief Type-safe access to SpatialGridMaxEntitiesPerCell configuration. */
    inline constexpr int SpatialGridMaxEntitiesPerCell = SPATIAL_GRID_MAX_ENTITIES_PER_CELL;

    /** @brief Type-safe access to SpatialGridMaxStaticPerCell configuration. */
    inline constexpr int SpatialGridMaxStaticPerCell = SPATIAL_GRID_MAX_STATIC_PER_CELL;

    /** @brief Type-safe access to SpatialGridMaxDynamicPerCell configuration. */
    inline constexpr int SpatialGridMaxDynamicPerCell = SPATIAL_GRID_MAX_DYNAMIC_PER_CELL;

    // Physics

    /** @brief Type-safe access to PhysicsMaxEntities configuration. */
    inline constexpr int PhysicsMaxEntities = PHYSICS_MAX_ENTITIES;

    /** @brief Type-safe access to PhysicsMaxContacts configuration. */
    inline constexpr int PhysicsMaxContacts = PHYSICS_MAX_CONTACTS;

    /** @brief Type-safe access to PhysicsMaxPairs configuration. */
    inline constexpr int PhysicsMaxPairs = PHYSICS_MAX_PAIRS;

    /** @brief Type-safe access to PhysicsMaxCandidatesPerBody configuration. */
    inline constexpr int PhysicsMaxCandidatesPerBody = PHYSICS_MAX_CANDIDATES_PER_BODY;
    /** @brief Type-safe access to PhysicsBias configuration. */
    inline constexpr float PhysicsBias = PHYSICS_BIAS;

    /** @brief Type-safe access to PhysicsSlop configuration. */
    inline constexpr float PhysicsSlop = PHYSICS_SLOP;

    /** @brief Type-safe access to PhysicsRestThreshold configuration. */
    inline constexpr float PhysicsRestThreshold = PHYSICS_REST_THRESHOLD;

    /** @brief Type-safe access to VelocityIterations configuration. */
    inline constexpr int VelocityIterations = PIXELROOT32_VELOCITY_ITERATIONS;

    // Gameplay Framework

    /** @brief Type-safe access to GameplayEventQueueCapacity configuration. */
    inline constexpr int GameplayEventQueueCapacity = GAMEPLAY_EVENT_QUEUE_CAPACITY;

    /** @brief Type-safe access to GameplayMaxInteractiveActors configuration. */
    inline constexpr int GameplayMaxInteractiveActors = GAMEPLAY_MAX_INTERACTIVE_ACTORS;

    /** @brief Type-safe access to SpatialQueryMaxRadius configuration. */
    inline constexpr int SpatialQueryMaxRadius = SPATIAL_QUERY_MAX_RADIUS;

    // Dialog Limits

    /** @brief Type-safe access to DialogMaxChoices configuration. */
    inline constexpr uint8_t DialogMaxChoices = PIXELROOT32_DIALOG_MAX_CHOICES;

    /** @brief Type-safe access to DialogMaxWrappedLines configuration. */
    inline constexpr uint8_t DialogMaxWrappedLines = PIXELROOT32_DIALOG_MAX_WRAPPED_LINES;

    // Networking

    #if PIXELROOT32_ENABLE_NETWORKING

    /** @brief Type-safe access to EnableNetworking configuration. */
    inline constexpr bool EnableNetworking = true;
    #else

    /** @brief Type-safe access to EnableNetworking configuration. */
    inline constexpr bool EnableNetworking = false;
    #endif

    /** @brief Type-safe access to NetMaxPeers configuration. */
    inline constexpr uint8_t NetMaxPeers = PIXELROOT32_NET_MAX_PEERS;

    /** @brief Type-safe access to NetRxQueueCapacity configuration. */
    inline constexpr uint16_t NetRxQueueCapacity = PIXELROOT32_NET_RX_QUEUE_CAPACITY;

    /** @brief Type-safe access to NetTxQueueCapacity configuration. */
    inline constexpr uint16_t NetTxQueueCapacity = PIXELROOT32_NET_TX_QUEUE_CAPACITY;

    /** @brief Type-safe access to NetMaxPayload configuration. */
    inline constexpr uint16_t NetMaxPayload = PIXELROOT32_NET_MAX_PAYLOAD;

    /** @brief Type-safe access to NetHeaderSize configuration. */
    inline constexpr uint16_t NetHeaderSize = PIXELROOT32_NET_HEADER_SIZE;

    /** @brief Type-safe access to NetAckTimeoutMs configuration. */
    inline constexpr uint16_t NetAckTimeoutMs = PIXELROOT32_NET_ACK_TIMEOUT_MS;

    /** @brief Type-safe access to NetPeerTimeoutMs configuration. */
    inline constexpr uint16_t NetPeerTimeoutMs = PIXELROOT32_NET_PEER_TIMEOUT_MS;

    /** @brief Type-safe access to NetHelloIntervalMs configuration. */
    inline constexpr uint16_t NetHelloIntervalMs = PIXELROOT32_NET_HELLO_INTERVAL_MS;

    /** @brief Type-safe access to NetMaxRetries configuration. */
    inline constexpr uint8_t NetMaxRetries = PIXELROOT32_NET_MAX_RETRIES;

    /** @brief Type-safe access to NetProtocolVersion configuration. */
    inline constexpr uint8_t NetProtocolVersion = PIXELROOT32_NET_PROTOCOL_VERSION;

    // Networking constraints. Failing the build is better than discovering at
    // runtime that a frame overflows ESP-NOW's 250-byte limit, that a peer
    // table exceeds the hardware ceiling, or that a ring buffer's mask
    // indexing silently aliases slots.

    /** @brief A message must be able to carry at least one application byte. */
    static_assert(NetMaxPayload > 0,
                  "NetMaxPayload must be greater than 0");

    /** @brief One frame is at most 250 bytes, protocol header included. */
    static_assert(NetMaxPayload + NetHeaderSize <= 250,
                  "NetMaxPayload + NetHeaderSize must fit one ESP-NOW frame (<= 250 bytes)");

    /** @brief The table may be as small as 1 and never exceeds ESP-NOW's 20. */
    static_assert(NetMaxPeers >= 1 && NetMaxPeers <= 20,
                  "NetMaxPeers must be between 1 and 20 (ESP-NOW hardware limit)");

    /** @brief Giving up without ever retrying would make reliability a lie. */
    static_assert(NetMaxRetries >= 1,
                  "NetMaxRetries must be at least 1");

    /** @brief Ring buffers index with a mask, so the capacity is a power of two. */
    static_assert(NetRxQueueCapacity >= 2 &&
                  (NetRxQueueCapacity & (NetRxQueueCapacity - 1)) == 0,
                  "NetRxQueueCapacity must be a power of two >= 2");

    /** @brief Ring buffers index with a mask, so the capacity is a power of two. */
    static_assert(NetTxQueueCapacity >= 2 &&
                  (NetTxQueueCapacity & (NetTxQueueCapacity - 1)) == 0,
                  "NetTxQueueCapacity must be a power of two >= 2");

    // Persistence

    #if PIXELROOT32_ENABLE_PERSISTENCE

    /** @brief Type-safe access to EnablePersistence configuration. */
    inline constexpr bool EnablePersistence = true;
    #else

    /** @brief Type-safe access to EnablePersistence configuration. */
    inline constexpr bool EnablePersistence = false;
    #endif

    #if PIXELROOT32_ENABLE_SD_STORAGE

    /** @brief Type-safe access to EnableSdStorage configuration. */
    inline constexpr bool EnableSdStorage = true;
    #else

    /** @brief Type-safe access to EnableSdStorage configuration. */
    inline constexpr bool EnableSdStorage = false;
    #endif

    // Deprecated for backward compatibility

    /** @brief Type-safe access to PhysicsRelaxationIterations configuration. */
    inline constexpr int PhysicsRelaxationIterations = VelocityIterations;

    // Profiling & Debug
    #ifdef PIXELROOT32_ENABLE_PROFILING

    /** @brief Type-safe access to EnableProfiling configuration. */
    inline constexpr bool EnableProfiling = true;
    #else

    /** @brief Type-safe access to EnableProfiling configuration. */
    inline constexpr bool EnableProfiling = false;
    #endif

    #if PIXELROOT32_ENABLE_RENDER_TELEMETRY

    /** @brief Type-safe access to EnableRenderTelemetry configuration. */
    inline constexpr bool EnableRenderTelemetry = true;
    #else

    /** @brief Type-safe access to EnableRenderTelemetry configuration. */
    inline constexpr bool EnableRenderTelemetry = false;
    #endif

    #if PIXELROOT32_ENABLE_PIXEL_COUNTER

    /** @brief Type-safe access to EnablePixelCounter configuration. */
    inline constexpr bool EnablePixelCounter = true;
    #else

    /** @brief Type-safe access to EnablePixelCounter configuration. */
    inline constexpr bool EnablePixelCounter = false;
    #endif

    #if PIXELROOT32_ENABLE_DIRTY_REGION_PROFILING && defined(PIXELROOT32_DEBUG_MODE)

    /** @brief Type-safe access to EnableDirtyRegionProfiling configuration. */
    inline constexpr bool EnableDirtyRegionProfiling = true;
    #else

    /** @brief Type-safe access to EnableDirtyRegionProfiling configuration. */
    inline constexpr bool EnableDirtyRegionProfiling = false;
    #endif

    #ifdef PIXELROOT32_ENABLE_DEBUG_OVERLAY

    /** @brief Type-safe access to EnableDebugOverlay configuration. */
    inline constexpr bool EnableDebugOverlay = true;
    #else

    /** @brief Type-safe access to EnableDebugOverlay configuration. */
    inline constexpr bool EnableDebugOverlay = false;
    #endif

    #ifdef PIXELROOT32_DEBUG_MODE

    /** @brief Type-safe access to EnableLogging configuration. */
    inline constexpr bool EnableLogging = true;
    #else

    /** @brief Type-safe access to EnableLogging configuration. */
    inline constexpr bool EnableLogging = false;
    #endif

    // Sprites
    #ifdef PIXELROOT32_ENABLE_2BPP_SPRITES

    /** @brief Type-safe access to Enable2BppSprites configuration. */
    inline constexpr bool Enable2BppSprites = true;
    #else

    /** @brief Type-safe access to Enable2BppSprites configuration. */
    inline constexpr bool Enable2BppSprites = false;
    #endif

    #ifdef PIXELROOT32_ENABLE_4BPP_SPRITES

    /** @brief Type-safe access to Enable4BppSprites configuration. */
    inline constexpr bool Enable4BppSprites = true;
    #else

    /** @brief Type-safe access to Enable4BppSprites configuration. */
    inline constexpr bool Enable4BppSprites = false;
    #endif

    #ifdef PIXELROOT32_ENABLE_SCENE_ARENA

    /** @brief Type-safe access to EnableSceneArena configuration. */
    inline constexpr bool EnableSceneArena = true;
    #else

    /** @brief Type-safe access to EnableSceneArena configuration. */
    inline constexpr bool EnableSceneArena = false;
    #endif

    #ifndef PIXELROOT32_ENABLE_TILE_ANIMATIONS

    /** @brief Type-safe access to EnableTileAnimations configuration. */
    inline constexpr bool EnableTileAnimations = false;
    #else

    /** @brief Type-safe access to EnableTileAnimations configuration. */
    inline constexpr bool EnableTileAnimations = true;
    #endif

    #if PIXELROOT32_ENABLE_STATIC_TILEMAP_FB_CACHE

    /** @brief Type-safe access to EnableStaticTilemapFbCache configuration. */
    inline constexpr bool EnableStaticTilemapFbCache = true;
    #else

    /** @brief Type-safe access to EnableStaticTilemapFbCache configuration. */
    inline constexpr bool EnableStaticTilemapFbCache = false;
    #endif

    #if PIXELROOT32_ENABLE_CAMERA_EFFECTS

    /** @brief Type-safe access to EnableCameraEffects configuration. */
    inline constexpr bool EnableCameraEffects = true;
    #else

    /** @brief Type-safe access to EnableCameraEffects configuration. */
    inline constexpr bool EnableCameraEffects = false;
    #endif

    #if PIXELROOT32_ENABLE_DIRTY_REGIONS

    /** @brief Type-safe access to EnableDirtyRegions configuration. */
    inline constexpr bool EnableDirtyRegions = true;
    #else

    /** @brief Type-safe access to EnableDirtyRegions configuration. */
    inline constexpr bool EnableDirtyRegions = false;
    #endif

    #if PIXELROOT32_ENABLE_PARTIAL_PRESENT

    /** @brief Type-safe access to EnablePartialPresent configuration. */
    inline constexpr bool EnablePartialPresent = true;
    #else

    /** @brief Type-safe access to EnablePartialPresent configuration. */
    inline constexpr bool EnablePartialPresent = false;
    #endif

    #if PIXELROOT32_ENABLE_STATIC_LAYER_SNAPSHOT

    /** @brief Type-safe access to EnableStaticLayerSnapshot configuration. */
    inline constexpr bool EnableStaticLayerSnapshot = true;
    #else

    /** @brief Type-safe access to EnableStaticLayerSnapshot configuration. */
    inline constexpr bool EnableStaticLayerSnapshot = false;
    #endif

    #if PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT

    /** @brief Type-safe access to EnableScrollingLayerSnapshot configuration. */
    inline constexpr bool EnableScrollingLayerSnapshot = true;
    #else

    /** @brief Type-safe access to EnableScrollingLayerSnapshot configuration. */
    inline constexpr bool EnableScrollingLayerSnapshot = false;
    #endif

    #if PIXELROOT32_ENABLE_SCENE_TRANSITIONS

    /** @brief Type-safe access to EnableSceneTransitions configuration. */
    inline constexpr bool EnableSceneTransitions = true;
    #else

    /** @brief Type-safe access to EnableSceneTransitions configuration. */
    inline constexpr bool EnableSceneTransitions = false;
    #endif

    #if PIXELROOT32_ENABLE_GAMEPLAY_EVENTS

    /** @brief Type-safe access to EnableGameplayEvents configuration. */
    inline constexpr bool EnableGameplayEvents = true;
    #else

    /** @brief Type-safe access to EnableGameplayEvents configuration. */
    inline constexpr bool EnableGameplayEvents = false;
    #endif

    #if PIXELROOT32_ENABLE_INTERACTION_TRIGGERS

    /** @brief Type-safe access to EnableInteractionTriggers configuration. */
    inline constexpr bool EnableInteractionTriggers = true;
    #else

    /** @brief Type-safe access to EnableInteractionTriggers configuration. */
    inline constexpr bool EnableInteractionTriggers = false;
    #endif

    #if PIXELROOT32_ENABLE_SPATIAL_QUERY

    /** @brief Type-safe access to EnableSpatialQuery configuration. */
    inline constexpr bool EnableSpatialQuery = true;
    #else

    /** @brief Type-safe access to EnableSpatialQuery configuration. */
    inline constexpr bool EnableSpatialQuery = false;
    #endif

    #if PIXELROOT32_ENABLE_DEPTH_SORT

    /** @brief Type-safe access to EnableDepthSort configuration. */
    inline constexpr bool EnableDepthSort = true;
    #else

    /** @brief Type-safe access to EnableDepthSort configuration. */
    inline constexpr bool EnableDepthSort = false;
    #endif

    #if PIXELROOT32_ENABLE_GAMEPLAY_STATE_MACHINE

    /** @brief Type-safe access to EnableGameplayStateMachine configuration. */
    inline constexpr bool EnableGameplayStateMachine = true;
    #else

    /** @brief Type-safe access to EnableGameplayStateMachine configuration. */
    inline constexpr bool EnableGameplayStateMachine = false;
    #endif

    #if PIXELROOT32_ENABLE_GAMEPLAY_OBJECT_POOL

    /** @brief Type-safe access to EnableGameplayObjectPool configuration. */
    inline constexpr bool EnableGameplayObjectPool = true;
    #else

    /** @brief Type-safe access to EnableGameplayObjectPool configuration. */
    inline constexpr bool EnableGameplayObjectPool = false;
    #endif

    #if PIXELROOT32_ENABLE_GAMEPLAY_GRID_SPACE

    /** @brief Type-safe access to EnableGameplayGridSpace configuration. */
    inline constexpr bool EnableGameplayGridSpace = true;
    #else

    /** @brief Type-safe access to EnableGameplayGridSpace configuration. */
    inline constexpr bool EnableGameplayGridSpace = false;
    #endif

    #if PIXELROOT32_ENABLE_GAMEPLAY_ROOM

    /** @brief Type-safe access to EnableGameplayRoom configuration. */
    inline constexpr bool EnableGameplayRoom = true;
    #else

    /** @brief Type-safe access to EnableGameplayRoom configuration. */
    inline constexpr bool EnableGameplayRoom = false;
    #endif

    #if PIXELROOT32_ENABLE_CAMERA_TWEEN

    /** @brief Type-safe access to EnableCameraTween configuration. */
    inline constexpr bool EnableCameraTween = true;
    #else

    /** @brief Type-safe access to EnableCameraTween configuration. */
    inline constexpr bool EnableCameraTween = false;
    #endif

    #if PIXELROOT32_ENABLE_PROJECTION

    /** @brief Type-safe access to EnableProjection configuration. */
    inline constexpr bool EnableProjection = true;
    #else

    /** @brief Type-safe access to EnableProjection configuration. */
    inline constexpr bool EnableProjection = false;
    #endif

    #if PIXELROOT32_ENABLE_DIALOG

    /** @brief Type-safe access to EnableDialog configuration. */
    inline constexpr bool EnableDialog = true;
    #else

    /** @brief Type-safe access to EnableDialog configuration. */
    inline constexpr bool EnableDialog = false;
    #endif

    #if PIXELROOT32_ENABLE_FONT_LATIN1

    /** @brief Type-safe access to EnableFontLatin1 configuration. */
    inline constexpr bool EnableFontLatin1 = true;
    #else

    /** @brief Type-safe access to EnableFontLatin1 configuration. */
    inline constexpr bool EnableFontLatin1 = false;
    #endif

    inline unsigned long profilerMicros() {
        return micros();
    }
}
