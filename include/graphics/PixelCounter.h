/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 *
 * Debug-only decoded-vs-written pixel counter for the blit paths.
 *
 * Why it exists: the analysis doc proposes clamping a sprite span once (P6)
 * and skipping interior transparent runs (P7), both justified by "fewer
 * decoded pixels". Neither number is observable today, so this module counts,
 * per blit family, how many source pixels the inner loop examined (decoded)
 * and how many it stored (written). The gap is the work a span clamp or a run
 * table could remove.
 *
 * Cost model: `PIXELROOT32_ENABLE_PIXEL_COUNTER` defaults to 0. With the flag
 * off every hook is an empty inline function and no storage exists, so the
 * blit loops compile to exactly what they did before. With the flag on the
 * counters are plain 32-bit adds, acceptable for a measurement build and
 * never shipped in a release.
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "platforms/PlatformDefaults.h"

namespace pixelroot32::graphics {

/**
 * @enum PixelSource
 * @brief Blit family a counted pixel belongs to.
 */
enum class PixelSource : uint8_t {
    Sprite1bpp = 0,  ///< 1bpp sprite or glyph blit.
    Sprite2bpp,      ///< 2bpp sprite blit.
    Sprite4bpp,      ///< 4bpp sprite blit.
    Tilemap,         ///< Any tilemap tile blit, whatever its bpp.
    Count
};

/** @brief Number of counters, one per PixelSource. */
static constexpr size_t kPixelSourceCount = static_cast<size_t>(PixelSource::Count);

/**
 * @struct PixelCounts
 * @brief Decoded and written pixel totals for one blit family.
 *
 * `decoded` counts source pixels the inner loop examined, including transparent
 * pixels and pixels later clipped by the screen edge. `written` counts pixels
 * that reached the framebuffer or the draw surface. `decoded - written` is the
 * waste a span clamp (P6) or a run table (P7) would remove.
 */
struct PixelCounts {
    uint32_t decoded = 0;  ///< Source pixels the inner loop examined.
    uint32_t written = 0;  ///< Pixels that reached the framebuffer.
};

#if PIXELROOT32_ENABLE_PIXEL_COUNTER

/** @brief Add @p count decoded pixels to @p source. */
void noteDecodedPixels(PixelSource source, uint32_t count = 1) noexcept;

/** @brief Add @p count written pixels to @p source. */
void noteWrittenPixels(PixelSource source, uint32_t count = 1) noexcept;

/** @brief Read the counters of one blit family. */
PixelCounts getPixelCounts(PixelSource source) noexcept;

/** @brief Sum every blit family's counters. */
PixelCounts getTotalPixelCounts() noexcept;

/** @brief Zero every counter, e.g. at the start of a measured frame. */
void resetPixelCounts() noexcept;

/**
 * @def PR32_PIXEL_DECODED
 * @brief Hot-path hook: record @p count decoded pixels of @p source.
 *
 * A macro, not a function, so the flag-off build expands it to nothing at the
 * call site: at the `native_test` coverage settings (-O0) an empty inline
 * function would still be emitted and called. With the flag on it is a plain
 * function call, which is fine for a measurement build.
 */
#define PR32_PIXEL_DECODED(source, count) \
    ::pixelroot32::graphics::noteDecodedPixels((source), (count))

/** @def PR32_PIXEL_WRITTEN
 *  @brief Hot-path hook: record one written pixel of @p source. */
#define PR32_PIXEL_WRITTEN(source) \
    ::pixelroot32::graphics::noteWrittenPixels((source))

#else

#define PR32_PIXEL_DECODED(source, count) ((void)(source), (void)(count))
#define PR32_PIXEL_WRITTEN(source) ((void)(source))

#endif

}  // namespace pixelroot32::graphics
