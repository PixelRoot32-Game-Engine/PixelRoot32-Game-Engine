/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */
#include "graphics/ScrollingLayerSnapshot.h"

#include <algorithm>
#include <cstring>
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
    captureCameraX = 0;
    captureCameraY = 0;
    captured = false;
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
    captureCameraX = 0;
    captureCameraY = 0;
    captured = false;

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
    captured = false;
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
    captured = false;
#endif
}

bool ScrollingLayerSnapshot::isValid() const {
#if PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    return captured;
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

#if PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
bool ScrollingLayerSnapshot::usable(Renderer& renderer) const {
    if (!snapshotBytes || bufferStride == 0 || bufferRows == 0) {
        return false;
    }
    // C9: without an 8bpp logical framebuffer there is no source or destination
    // for the row copies. SDL2/native reports null here; the MockDrawSurface in
    // the host suites is what makes a snapshot testable at all.
    if (renderer.getDrawSurface().getSpriteBuffer() == nullptr) {
        return false;
    }
    // C2/C6: a logical resolution change since allocation would make every
    // stride wrong, so report unusable instead of copying across the mismatch.
    const std::size_t viewW = bufferStride - 2u * static_cast<std::size_t>(bufferMarginX);
    const std::size_t viewH = bufferRows - 2u * static_cast<std::size_t>(bufferMarginY);
    return viewW == static_cast<std::size_t>(renderer.getLogicalWidth()) &&
           viewH == static_cast<std::size_t>(renderer.getLogicalHeight());
}
#endif

bool ScrollingLayerSnapshot::capture(Renderer& renderer, int cameraX, int cameraY,
                                     const ScrollingLayerDrawContext& ctx) {
#if !PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    (void)renderer;
    (void)cameraX;
    (void)cameraY;
    (void)ctx;
    return false;
#else
    // Nothing to draw the buffer with, or nothing to draw it into: the caller
    // must be able to draw normally instead.
    if (ctx.drawStaticLayers == nullptr || !usable(renderer)) {
        return false;
    }
    uint8_t* fb8 = renderer.getDrawSurface().getSpriteBuffer();
    const int viewW = renderer.getLogicalWidth();
    const int viewH = renderer.getLogicalHeight();
    const int sw = static_cast<int>(bufferStride);
    const int sh = static_cast<int>(bufferRows);

    // The buffer is the world rectangle [cameraX - marginX, cameraX - marginX + Sw).
    const int originX = cameraX - bufferMarginX;
    const int originY = cameraY - bufferMarginY;

    // With margin <= view / 2 each axis needs at most two view-sized panels to
    // cover the buffer; a margin of 0 needs exactly one.
    const int panelsX = (sw + viewW - 1) / viewW;
    const int panelsY = (sh + viewH - 1) / viewH;

    const int savedOffsetX = renderer.getXOffset();
    const int savedOffsetY = renderer.getYOffset();
    const std::size_t frameBytes = static_cast<std::size_t>(viewW) * static_cast<std::size_t>(viewH);

    for (int py = 0; py < panelsY; ++py) {
        for (int px = 0; px < panelsX; ++px) {
            const int panelX = originX + px * viewW;
            const int panelY = originY + py * viewH;
            renderer.setDisplayOffset(-panelX, -panelY);

            // Clear before every panel. A background that does not cover the
            // whole view would otherwise carry the previous panel's leftovers
            // into this one, and the buffer would hold something no frame ever
            // showed. Zero is the engine's own clear value for the 8bpp buffer.
            std::memset(fb8, 0, frameBytes);
            ctx.drawStaticLayers(ctx.user, renderer);

            // Copy this panel's intersection with the buffer. The last panel on
            // an axis is usually partial, which is why the size is clamped.
            const int copyW = std::min(viewW, sw - px * viewW);
            const int copyH = std::min(viewH, sh - py * viewH);
            uint8_t* dst = snapshotBytes.get() +
                           static_cast<std::size_t>(py * viewH) * bufferStride +
                           static_cast<std::size_t>(px * viewW);
            for (int row = 0; row < copyH; ++row) {
                std::memcpy(dst + static_cast<std::size_t>(row) * bufferStride,
                            fb8 + static_cast<std::size_t>(row) * viewW,
                            static_cast<std::size_t>(copyW));
            }
        }
    }

    // The caller's offset is part of its contract with the renderer; the panel
    // offsets above are an implementation detail it must never observe.
    renderer.setDisplayOffset(savedOffsetX, savedOffsetY);

    // Leave the view on the framebuffer. The buffer ends holding the last panel,
    // not the frame, and the caller captures before drawing its dynamic actors
    // and then continues drawing on top of what is there.
    const uint8_t* viewSrc = snapshotBytes.get() +
                             static_cast<std::size_t>(bufferMarginY) * bufferStride +
                             static_cast<std::size_t>(bufferMarginX);
    for (int row = 0; row < viewH; ++row) {
        std::memcpy(fb8 + static_cast<std::size_t>(row) * viewW,
                    viewSrc + static_cast<std::size_t>(row) * bufferStride,
                    static_cast<std::size_t>(viewW));
    }
    // Captured bytes bypass every draw path, so the present would skip them.
    renderer.markScrollingSnapshotRect(0, 0, viewW, viewH);

    captureCameraX = cameraX;
    captureCameraY = cameraY;
    captured = true;
    return true;
#endif
}

bool ScrollingLayerSnapshot::canRestore(int cameraX, int cameraY) const {
#if !PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    (void)cameraX;
    (void)cameraY;
    return false;
#else
    if (!captured || !snapshotBytes) {
        return false;
    }
    // Written as comparisons rather than std::abs so that an INT_MIN camera
    // cannot overflow the negation.
    const int dx = cameraX - captureCameraX;
    const int dy = cameraY - captureCameraY;
    if (dx < -bufferMarginX || dx > bufferMarginX) {
        return false;
    }
    if (dy < -bufferMarginY || dy > bufferMarginY) {
        return false;
    }
    return true;
#endif
}

bool ScrollingLayerSnapshot::restore(Renderer& renderer, int cameraX, int cameraY) {
#if !PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    (void)renderer;
    (void)cameraX;
    (void)cameraY;
    return false;
#else
    // Check everything before touching the framebuffer: a false return is the
    // caller's signal to redraw and capture, and a half-written frame would be
    // worse than the cache miss.
    if (!canRestore(cameraX, cameraY) || !usable(renderer)) {
        return false;
    }
    uint8_t* fb8 = renderer.getDrawSurface().getSpriteBuffer();
    const int viewW = renderer.getLogicalWidth();
    const int viewH = renderer.getLogicalHeight();

    const int dx = cameraX - captureCameraX;
    const int dy = cameraY - captureCameraY;

    // Same world window, slid by the camera delta: the buffer column that is
    // the view's left edge moves with the margin.
    const uint8_t* src = snapshotBytes.get() +
                         static_cast<std::size_t>(bufferMarginY + dy) * bufferStride +
                         static_cast<std::size_t>(bufferMarginX + dx);
    for (int row = 0; row < viewH; ++row) {
        // Row copy, not a contiguous block: the buffer has a wider stride than
        // the framebuffer, and the two never alias.
        std::memcpy(fb8 + static_cast<std::size_t>(row) * viewW,
                    src + static_cast<std::size_t>(row) * bufferStride,
                    static_cast<std::size_t>(viewW));
    }
    renderer.markScrollingSnapshotRect(0, 0, viewW, viewH);
    return true;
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
