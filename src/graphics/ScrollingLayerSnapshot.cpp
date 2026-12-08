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

void ScrollingLayerSnapshot::drawWorldRectIntoBuffer(Renderer& renderer,
                                                     const ScrollingLayerDrawContext& ctx,
                                                     int worldX, int worldY, int width,
                                                     int height, int bufferX, int bufferY) {
    uint8_t* fb8 = renderer.getDrawSurface().getSpriteBuffer();
    const int viewW = renderer.getLogicalWidth();
    const int viewH = renderer.getLogicalHeight();
    const std::size_t frameBytes =
        static_cast<std::size_t>(viewW) * static_cast<std::size_t>(viewH);

    // One callback draw covers exactly one view, and the rectangle is wider or
    // taller than that whenever a margin is non-zero, so it tiles.
    const int panelsX = (width + viewW - 1) / viewW;
    const int panelsY = (height + viewH - 1) / viewH;

    for (int py = 0; py < panelsY; ++py) {
        for (int px = 0; px < panelsX; ++px) {
            const int panelWorldX = worldX + px * viewW;
            const int panelWorldY = worldY + py * viewH;
            renderer.setDisplayOffset(-panelWorldX, -panelWorldY);

            // Clear before every panel. A background that does not cover the
            // whole view would otherwise carry the previous panel's leftovers
            // into this one, and the buffer would hold something no frame ever
            // showed. Zero is the engine's own clear value for the 8bpp buffer.
            std::memset(fb8, 0, frameBytes);
            ctx.drawStaticLayers(ctx.user, renderer);

            // Copy this panel's intersection with the rectangle. The last panel
            // on an axis is usually partial, which is why the size is clamped.
            const int copyW = std::min(viewW, width - px * viewW);
            const int copyH = std::min(viewH, height - py * viewH);
            uint8_t* dst = snapshotBytes.get() +
                           static_cast<std::size_t>(bufferY + py * viewH) * bufferStride +
                           static_cast<std::size_t>(bufferX + px * viewW);
            for (int row = 0; row < copyH; ++row) {
                std::memcpy(dst + static_cast<std::size_t>(row) * bufferStride,
                            fb8 + static_cast<std::size_t>(row) * viewW,
                            static_cast<std::size_t>(copyW));
            }
        }
    }
}

void ScrollingLayerSnapshot::copyViewToFramebuffer(uint8_t* fb8, int viewW, int viewH) const {
    const uint8_t* src = snapshotBytes.get() +
                         static_cast<std::size_t>(bufferMarginY) * bufferStride +
                         static_cast<std::size_t>(bufferMarginX);
    for (int row = 0; row < viewH; ++row) {
        std::memcpy(fb8 + static_cast<std::size_t>(row) * viewW,
                    src + static_cast<std::size_t>(row) * bufferStride,
                    static_cast<std::size_t>(viewW));
    }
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

    const int savedOffsetX = renderer.getXOffset();
    const int savedOffsetY = renderer.getYOffset();

    drawWorldRectIntoBuffer(renderer, ctx, originX, originY, sw, sh, 0, 0);

    // The caller's offset is part of its contract with the renderer; the panel
    // offsets above are an implementation detail it must never observe.
    renderer.setDisplayOffset(savedOffsetX, savedOffsetY);

    // Leave the view on the framebuffer: the buffer ends holding the last panel,
    // not the frame, and the caller captures before drawing its dynamic actors
    // and then continues drawing on top of what is there.
    copyViewToFramebuffer(fb8, viewW, viewH);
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

bool ScrollingLayerSnapshot::recenter(Renderer& renderer, int cameraX, int cameraY,
                                      const ScrollingLayerDrawContext& ctx) {
#if !PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    (void)renderer;
    (void)cameraX;
    (void)cameraY;
    (void)ctx;
    return false;
#else
    if (!captured || !snapshotBytes) {
        return false;
    }
    const int dx = cameraX - captureCameraX;
    const int dy = cameraY - captureCameraY;
    const int absDx = dx < 0 ? -dx : dx;
    const int absDy = dy < 0 ? -dy : dy;

    // Inside the margin restore() already covers it; beyond twice the margin the
    // exposed strip costs as much as a capture. Both are the caller's other
    // branch, not a failure of this one.
    if (absDx <= bufferMarginX && absDy <= bufferMarginY) {
        return false;
    }
    if (absDx > 2 * bufferMarginX || absDy > 2 * bufferMarginY) {
        return false;
    }
    if (ctx.drawStaticLayers == nullptr || !usable(renderer)) {
        return false;
    }

    uint8_t* fb8 = renderer.getDrawSurface().getSpriteBuffer();
    const int viewW = renderer.getLogicalWidth();
    const int viewH = renderer.getLogicalHeight();
    const int sw = static_cast<int>(bufferStride);
    const int sh = static_cast<int>(bufferRows);
    uint8_t* buf = snapshotBytes.get();

    // 1. Horizontal slide: each row keeps its overlapping columns. memmove, never
    // memcpy -- source and destination overlap, and the direction is what makes
    // a wrong copy silent corruption instead of a crash.
    if (dx != 0) {
        const int overlapCols = sw - absDx;
        for (int row = 0; row < sh; ++row) {
            uint8_t* rowStart = buf + static_cast<std::size_t>(row) * bufferStride;
            if (dx > 0) {
                std::memmove(rowStart, rowStart + dx,
                             static_cast<std::size_t>(overlapCols));
            } else {
                std::memmove(rowStart + static_cast<std::size_t>(-dx), rowStart,
                             static_cast<std::size_t>(overlapCols));
            }
        }
    }

    // 2. Vertical slide: whole rows, after every row is self-consistent again.
    if (dy != 0) {
        const int overlapRows = sh - absDy;
        const std::size_t blockBytes =
            static_cast<std::size_t>(overlapRows) * bufferStride;
        if (dy > 0) {
            std::memmove(buf, buf + static_cast<std::size_t>(dy) * bufferStride, blockBytes);
        } else {
            std::memmove(buf + static_cast<std::size_t>(-dy) * bufferStride, buf, blockBytes);
        }
    }

    // 3. Redraw the whole exposed strip, not just the part the view needs. The
    //    new margin IS those outer columns and rows, and the next restore() reads
    //    them; a narrower redraw would hand back stale bytes no frame ever had.
    const int savedOffsetX = renderer.getXOffset();
    const int savedOffsetY = renderer.getYOffset();
    const int originX = cameraX - bufferMarginX;
    const int originY = cameraY - bufferMarginY;

    if (dx != 0) {
        const int cols = absDx;
        const int bufferCol = dx > 0 ? sw - cols : 0;
        const int worldX = dx > 0 ? cameraX + viewW + bufferMarginX - cols
                                  : cameraX - bufferMarginX;
        drawWorldRectIntoBuffer(renderer, ctx, worldX, originY, cols, sh, bufferCol, 0);
    }
    if (dy != 0) {
        const int rows = absDy;
        const int bufferRow = dy > 0 ? sh - rows : 0;
        const int worldY = dy > 0 ? cameraY + viewH + bufferMarginY - rows
                                  : cameraY - bufferMarginY;
        drawWorldRectIntoBuffer(renderer, ctx, originX, worldY, sw, rows, 0, bufferRow);
    }

    renderer.setDisplayOffset(savedOffsetX, savedOffsetY);

    // Same closing contract as capture(): the view is on the framebuffer and
    // declared dirty, so the caller can carry on drawing its dynamic actors.
    copyViewToFramebuffer(fb8, viewW, viewH);
    renderer.markScrollingSnapshotRect(0, 0, viewW, viewH);

    captureCameraX = cameraX;
    captureCameraY = cameraY;
    return true;
#endif
}

void ScrollingLayerSnapshot::adviseFramebufferBeforeBeginFrame(Renderer& renderer, int cameraX,
                                                               int cameraY) const {
#if !PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    (void)renderer;
    (void)cameraX;
    (void)cameraY;
#else
    // Suppress the clear only on frames restore() will cover the whole view,
    // which is canRestore() plus a usable renderer: a size or driver mismatch
    // would make restore() refuse and leave the frame stale if the clear had
    // been skipped. Same public path as StaticLayerSnapshot's advice.
    renderer.accumulateFramebufferClearSuppressionAdvice(canRestore(cameraX, cameraY) &&
                                                         usable(renderer));
#endif
}

}  // namespace pixelroot32::graphics
