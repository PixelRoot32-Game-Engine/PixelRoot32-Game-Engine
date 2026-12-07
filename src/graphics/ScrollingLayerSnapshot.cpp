/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */
#include "graphics/ScrollingLayerSnapshot.h"

#include <limits>

#include "core/Log.h"
#include "platforms/EngineConfig.h"

namespace pixelroot32::graphics {

void ScrollingLayerSnapshot::clear() {
#if PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    snapshotBytes.reset();
    snapshotByteCount = 0;
    bufferStride = 0;
    bufferRows = 0;
    bufferMarginX = 0;
    bufferMarginY = 0;
    snapshotValid = false;
#endif
}

bool ScrollingLayerSnapshot::allocateForLogicalSize(int viewWidth, int viewHeight,
                                                    int marginX, int marginY) {
#if !PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    (void)viewWidth;
    (void)viewHeight;
    (void)marginX;
    (void)marginY;
    return false;
#else
    // A zero margin on one axis is the documented single-axis mode; zero on both
    // means the buffer IS the framebuffer, which StaticLayerSnapshot already
    // owns. A negative margin has no meaning at all -- it would shrink the
    // buffer below the view. Each margin also has to stay within half its axis,
    // because the cold capture draws the buffer in view-sized panels and that
    // only tiles while margin <= view / 2.
    if (viewWidth <= 0 || viewHeight <= 0) {
        clear();
        return false;
    }
    if (marginX < 0 || marginY < 0) {
        clear();
        return false;
    }
    if (marginX == 0 && marginY == 0) {
        clear();
        return false;
    }
    if (marginX > viewWidth / 2 || marginY > viewHeight / 2) {
        clear();
        return false;
    }

    const std::size_t stride =
        static_cast<std::size_t>(viewWidth) + 2u * static_cast<std::size_t>(marginX);
    const std::size_t rows =
        static_cast<std::size_t>(viewHeight) + 2u * static_cast<std::size_t>(marginY);

    // Both factors are > 0 here. On the ESP32 target size_t is 32 bits, where a
    // generous view plus margin can overflow the product; ask the allocator for
    // a wrong (small) buffer and the capture writes past it.
    if (rows > std::numeric_limits<std::size_t>::max() / stride) {
        clear();
        return false;
    }
    const std::size_t n = stride * rows;

    if (snapshotBytes && snapshotByteCount == n) {
        // Same size: keep the buffer, drop the contents. The geometry is
        // recorded again because a different (view, margin) split can produce
        // the same byte count, and the stride is what the row copy uses.
        bufferStride = stride;
        bufferRows = rows;
        bufferMarginX = marginX;
        bufferMarginY = marginY;
        invalidate();
        return true;
    }

    // The old buffer goes back to the allocator BEFORE the new request, so a
    // heap too fragmented to serve both sizes at once still has a chance. The
    // cost is that on failure the object owns nothing, so the validity flag has
    // to fall with the buffer it describes.
    snapshotBytes.reset();
    snapshotByteCount = 0;
    bufferStride = 0;
    bufferRows = 0;
    bufferMarginX = 0;
    bufferMarginY = 0;
    snapshotValid = false;

    // malloc (not operator new per STYLE_GUIDE); nullptr on OOM without abort.
    uint8_t* raw = static_cast<uint8_t*>(std::malloc(n));
    if (!raw) {
        // Logged rather than returned-and-forgotten: every method below now
        // reports "unavailable" and the caller draws normally, so the game still
        // looks right -- it just runs at its pre-cache speed forever, which is
        // exactly the regression a play-test does not catch. The log is compiled
        // out without PIXELROOT32_DEBUG_MODE, which is why this is
        // `[[nodiscard]]` as well.
        pixelroot32::core::logging::log(
            pixelroot32::core::logging::LogLevel::Error,
            "[ScrollingLayerSnapshot] Could not reserve %dx%d + margin %dx%d (%u bytes) "
            "for the scrolling layer cache; falling back to drawing it every frame.",
            viewWidth, viewHeight, marginX, marginY, static_cast<unsigned>(n));
        return false;
    }
    snapshotBytes.reset(raw);
    snapshotByteCount = n;
    bufferStride = stride;
    bufferRows = rows;
    bufferMarginX = marginX;
    bufferMarginY = marginY;
    snapshotValid = false;
    return true;
#endif
}

bool ScrollingLayerSnapshot::allocateForRenderer(const Renderer& renderer, int marginX,
                                                 int marginY) {
    return allocateForLogicalSize(renderer.getLogicalWidth(), renderer.getLogicalHeight(),
                                  marginX, marginY);
}

void ScrollingLayerSnapshot::invalidate() {
#if PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    snapshotValid = false;
#endif
}

bool ScrollingLayerSnapshot::isValid() const {
#if PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    return snapshotValid;
#else
    return false;
#endif
}

std::size_t ScrollingLayerSnapshot::reservedByteCount() const {
#if PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    return snapshotByteCount;
#else
    return 0;
#endif
}

bool ScrollingLayerSnapshot::capture(Renderer& renderer, int cameraX, int cameraY) {
#if !PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    (void)renderer;
    (void)cameraX;
    (void)cameraY;
    return false;
#else
    // TODO(T3): draw the buffer in view-sized panels, copy the view back to the
    // framebuffer, mark it, restore the incoming display offset and anchor the
    // snapshot at (cameraX, cameraY). Until then no capture exists, so nothing
    // may claim to be restorable.
    (void)renderer;
    (void)cameraX;
    (void)cameraY;
    return false;
#endif
}

bool ScrollingLayerSnapshot::canRestore(int cameraX, int cameraY) const {
#if !PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    (void)cameraX;
    (void)cameraY;
    return false;
#else
    // TODO(T3/T4): true only with a stored capture (anchor + geometry) and a
    // delta within the margin on each axis. There is no capture yet, so the
    // whole contract today is "not valid, not restorable".
    (void)cameraX;
    (void)cameraY;
    return false;
#endif
}

bool ScrollingLayerSnapshot::restore(Renderer& renderer, int cameraX, int cameraY) {
#if !PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    (void)renderer;
    (void)cameraX;
    (void)cameraY;
    return false;
#else
    // TODO(T4): row-copy the view out of the buffer and mark the repainted
    // W x H through the renderer's public dirty-mark entry.
    (void)renderer;
    (void)cameraX;
    (void)cameraY;
    return false;
#endif
}

bool ScrollingLayerSnapshot::recenter(Renderer& renderer, int cameraX, int cameraY) {
#if !PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    (void)renderer;
    (void)cameraX;
    (void)cameraY;
    return false;
#else
    // TODO(T4): slide the overlap inside the buffer, redraw the exposed strip,
    // leave the view on the framebuffer, mark it and restore the display offset.
    (void)renderer;
    (void)cameraX;
    (void)cameraY;
    return false;
#endif
}

void ScrollingLayerSnapshot::adviseFramebufferBeforeBeginFrame(Renderer& renderer) const {
#if !PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    (void)renderer;
#else
    // TODO(T4): advise suppression only on frames restore() will cover the
    // framebuffer itself. Silently skipping it costs a redundant clear, never a
    // wrong frame, so a no-op is the safe placeholder.
    (void)renderer;
#endif
}

}  // namespace pixelroot32::graphics
