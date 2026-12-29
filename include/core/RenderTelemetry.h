/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */
#pragma once

#include <cstdint>

/**
 * @file RenderTelemetry.h
 * @brief Per-frame record of where a frame's time went.
 *
 * The engine already logs averages once a second (Engine for
 * update/events/draw/present, TFT_eSPI_Drawer for the bus stages). That is
 * enough to read a steady state on a serial monitor, and not enough to
 * reconcile the two halves of the frame: the logger splits its windows by its
 * own `millis()` boundary, prints one stage at a time, and cannot say how much
 * of `draw` was the framebuffer clear.
 *
 * This module collects one record per frame and hands it to a single sink, so a
 * harness can emit its own row (CSV, JSON, whatever) with the pieces aligned to
 * the same frame. Nothing here formats, prints or allocates: the sink owns all
 * of that.
 *
 * ## Cost when unused
 *
 * The struct and these functions are always compiled, but every call site is
 * wrapped in `#if PIXELROOT32_ENABLE_RENDER_TELEMETRY`, which defaults to 0
 * (PlatformDefaults.h). With the flag off no translation unit references these
 * symbols, and `-ffunction-sections -Wl,--gc-sections` drops the whole module
 * from the image. The flag on adds one `micros()` pair that already exists when
 * `PIXELROOT32_ENABLE_PROFILING` is on: Engine reuses the profiler's marks
 * instead of reading the clock twice.
 *
 * ## What is measured, and against what
 *
 * - `updateUs` / `eventsUs` / `drawUs` / `presentUs` mirror the Engine's own
 *   split: update (input + scene) | platform events | draw (beginFrame + scene
 *   draw + transition + overlay) | present (the DrawSurface's call).
 * - `clearUs` is the part of `drawUs` spent inside `Renderer::beginFrame`
 *   clearing or selectively restoring the framebuffer. Subtract it from
 *   `drawUs` to get the cost of actually drawing.
 * - `bus*Us` are the stages inside `TFT_eSPI_Drawer::sendBufferScaled`. Because
 *   the driver defers the last DMA block, `busWaitUs` and `busEndUs` accumulate
 *   the *previous* frame's tail, charged to the frame that flushes it. Over a
 *   run of frames the averages stay comparable; a single frame's wait/end pair
 *   belongs to its predecessor.
 * - `dirtyMarkedCells` / `dirtyTotalCells` describe the *previous* frame's
 *   dirty grid, read by `Renderer::beginFrame` before it swaps: that is the
 *   coverage this frame's clear had to restore, which is the number a partial
 *   present would use.
 */

namespace pixelroot32::core::telemetry {

/**
 * @struct FrameTelemetry
 * @brief One frame's timing breakdown. Plain data; no ownership.
 */
struct FrameTelemetry {
    uint32_t frameIndex = 0;      ///< Frames since boot, counted by beginFrame().
    bool     redrew = false;      ///< False when the engine skipped draw()/present().
    bool     presentedBanded = false; ///< True when the present sent row bands, not the full window.

    uint32_t updateUs = 0;        ///< Input + scene update.
    uint32_t eventsUs = 0;        ///< Platform event poll (DrawSurface::processEvents).
    uint32_t drawUs = 0;          ///< Engine::draw() wall time, clear included.
    uint32_t clearUs = 0;         ///< Subset of drawUs spent in Renderer::beginFrame().
    uint32_t presentUs = 0;       ///< DrawSurface::present() wall time.

    uint32_t busSetupUs = 0;      ///< startWrite + setAddrWindow.
    uint32_t busScaleUs = 0;      ///< 8bpp -> RGB565/RGB444 line assembly.
    uint32_t busPushUs = 0;       ///< pushPixelsDMA submission.
    uint32_t busWaitUs = 0;       ///< dmaWait(); includes the deferred tail of the previous frame.
    uint32_t busEndUs = 0;        ///< endWrite(); likewise the previous frame's tail.
    uint32_t busTotalUs = 0;      ///< Whole sendBufferScaled() call.
    uint32_t busBytes = 0;        ///< Bytes handed to the panel for this frame.

    uint32_t dirtyMarkedCells = 0; ///< Cells the previous frame touched.
    uint32_t dirtyTotalCells = 0;  ///< Cells in the dirty grid (0 when regions are off).
};

/// @brief Sink signature. Called once per frame from finalizeFrame().
using Sink = void (*)(const FrameTelemetry&);

/**
 * @brief Installs the sink that receives finished frames.
 *
 * One sink for the process, matching the engine's single-engine model. Passing
 * nullptr detaches it, after which finalizeFrame() does nothing.
 */
void setSink(Sink sink);

/// @brief Currently installed sink, or nullptr.
Sink sink();

/**
 * @brief Starts a frame record.
 *
 * Clears every per-frame field, advances `frameIndex` and keeps the sink
 * installed. Call once per iteration, before the first note, including
 * iterations that end up skipping draw/present.
 */
void beginFrame();

void noteUpdate(uint32_t us);
void noteEvents(uint32_t us);

/// @brief Records the whole draw() cost and the clear subset of it.
void noteDraw(uint32_t drawUs, uint32_t clearUs);

/// @brief Records the clear subset on its own, for callers that arrive later.
void noteClear(uint32_t us);

void notePresent(uint32_t us);

/// @brief Records whether the frame was sent as row bands instead of the full window.
/// Set by Renderer::presentPartial(); false is the full-frame present.
void notePresentBanded(bool banded);

/**
 * @brief Records the driver's bus stages for one present.
 *
 * @param setupUs Start of transaction plus address window.
 * @param scaleUs Line assembly from the 8bpp framebuffer.
 * @param pushUs  DMA submission calls.
 * @param waitUs  DMA waits (carries the previous frame's deferred tail).
 * @param endUs   endWrite() (likewise).
 * @param totalUs Whole sendBufferScaled() call.
 * @param bytes   Bytes pushed to the panel.
 */
void noteBus(uint32_t setupUs, uint32_t scaleUs, uint32_t pushUs,
             uint32_t waitUs, uint32_t endUs, uint32_t totalUs, uint32_t bytes);

/// @brief Records the previous frame's dirty coverage.
void noteDirty(uint32_t markedCells, uint32_t totalCells);

/**
 * @brief Closes the frame and hands it to the sink.
 * @param redrew Whether draw() and present() ran for this frame.
 */
void finalizeFrame(bool redrew);

/// @brief The record being filled, for callers that want to read a field back.
const FrameTelemetry& currentFrame();

/**
 * @brief marked / total, or 0 when the grid is unknown.
 *
 * Kept as a helper so every consumer (harnesses, tests, logs) divides the same
 * way and reports a comparable ratio.
 */
float dirtyRatio();

}  // namespace pixelroot32::core::telemetry
