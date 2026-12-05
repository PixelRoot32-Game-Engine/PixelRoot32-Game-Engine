/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */
#pragma once

#include <cstdint>

#include "graphics/DirtyGrid.h"

namespace pixelroot32::graphics {

/**
 * @struct RowSpan
 * @brief A half-open run of rows, `[y0, y1)`, in the logical framebuffer.
 *
 * The unit a partial present works in. Bands are always full width: the SPI
 * window the driver opens is `physicalWidth` wide, and splitting it
 * horizontally would cost one address window per piece for a handful of bytes.
 */
struct RowSpan {
    uint16_t y0 = 0;
    uint16_t y1 = 0;
};

/**
 * @class PresentBands
 * @brief The rows a frame still has to send, built from the dirty grid.
 *
 * At most `kMaxBands` runs. Every band costs a `setAddrWindow()` (~12 µs on the
 * ESP32 boards measured) on top of the bytes it carries, and at 55 MHz one
 * logical row of a 320 px frame is ~66 µs, so a handful of bands is the whole
 * budget: past that the overlap is gone and the addresses cost more than the
 * rows they save. When the frame needs more, the builder merges the two bands
 * with the smallest gap until it fits.
 */
class PresentBands {
public:
    static constexpr int kMaxBands = 8;

    /**
     * Coverage above which a banded present is pointless: past this much of the
     * frame, the bands describe nearly the whole window and the full-frame push
     * is both simpler and faster.
     */
    static constexpr float kFullFrameThreshold = 0.75f;

    RowSpan spans[kMaxBands];  ///< Bands in increasing `y0`, non-overlapping.
    int count = 0;             ///< Bands filled in `spans`.
    int rows = 0;              ///< Logical rows covered by the bands, gaps excluded.
};

/**
 * @brief Builds the rows a frame has to present from the dirty grid.
 *
 * A frame must send every cell it painted **this** frame (`curr`) plus every
 * cell it painted the previous one (`prev`). The second half is not obvious:
 * `Renderer::beginFrame` blanks or restores the `prev` cells, so their pixels
 * in the framebuffer are now background — and the panel is still showing the
 * mover that was there. Sending only `curr` would leave a trail of the
 * previous frame's sprites behind every moving thing.
 *
 * Returns false when the caller must fall back to a full-frame present:
 *
 * - the grid is fully dirty (a full clear happened);
 * - the frame covers at least `kFullFrameThreshold` of the height;
 * - nothing is marked, or the grid has more rows than this builder can hold.
 *
 * That third case is deliberate. Presenting nothing is the correct answer for a
 * frame that changed nothing, but "nothing was marked" is also what a scene that
 * painted around the grid would look like, so the fallback stays the full frame
 * and no scene can lose pixels to an untracked draw.
 *
 * @param grid          Dirty grid of the frame being presented.
 * @param logicalHeight Height of the framebuffer, in pixels.
 * @param out           Filled with the bands when this returns true.
 * @return true when `out` holds at least one band to present.
 */
bool buildPresentBands(const DirtyGrid& grid, int logicalHeight, PresentBands& out);

}  // namespace pixelroot32::graphics
