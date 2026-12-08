/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */
#include "graphics/PixelCounter.h"

#if PIXELROOT32_ENABLE_PIXEL_COUNTER

namespace pixelroot32::graphics {
namespace {

PixelCounts gPixelCounts[kPixelSourceCount];

inline bool validSource(PixelSource source) noexcept {
    return static_cast<size_t>(source) < kPixelSourceCount;
}

}  // namespace

void noteDecodedPixels(PixelSource source, uint32_t count) noexcept {
    if (validSource(source)) {
        gPixelCounts[static_cast<size_t>(source)].decoded += count;
    }
}

void noteWrittenPixels(PixelSource source, uint32_t count) noexcept {
    if (validSource(source)) {
        gPixelCounts[static_cast<size_t>(source)].written += count;
    }
}

PixelCounts getPixelCounts(PixelSource source) noexcept {
    if (!validSource(source)) {
        return PixelCounts{};
    }
    return gPixelCounts[static_cast<size_t>(source)];
}

PixelCounts getTotalPixelCounts() noexcept {
    PixelCounts total;
    for (size_t i = 0; i < kPixelSourceCount; ++i) {
        total.decoded += gPixelCounts[i].decoded;
        total.written += gPixelCounts[i].written;
    }
    return total;
}

void resetPixelCounts() noexcept {
    for (size_t i = 0; i < kPixelSourceCount; ++i) {
        gPixelCounts[i] = PixelCounts{};
    }
}

}  // namespace pixelroot32::graphics

#endif  // PIXELROOT32_ENABLE_PIXEL_COUNTER
