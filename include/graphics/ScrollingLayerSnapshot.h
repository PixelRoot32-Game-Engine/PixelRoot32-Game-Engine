/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "platforms/PlatformDefaults.h"

#if PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
#include <cstdlib>
#include <memory>
#endif

#include "graphics/Renderer.h"

namespace pixelroot32::graphics {

/**
 * @struct ScrollingLayerDrawContext
 * @brief Pointer-to-function pair that draws the static layers in world space.
 *
 * The style guide forbids `std::function`, so the caller hands over a plain
 * function pointer plus its own opaque context. The snapshot never draws
 * anything itself: it decides WHICH panel of the world to render and at what
 * display offset, and the callback is expected to draw in world coordinates so
 * that the renderer's offset places it correctly. That keeps the class
 * independent of how -- or with what -- the background is drawn.
 */
struct ScrollingLayerDrawContext {
    /// Caller-owned state, passed straight through to `drawStaticLayers`.
    void* user = nullptr;

    /**
     * @brief Draws the static layers for the current display offset.
     *
     * Called once per panel during capture(), with the renderer's display
     * offset already set to the panel's world origin. Draw in world
     * coordinates; the renderer applies the offset.
     */
    void (*drawStaticLayers)(void* user, Renderer& renderer) = nullptr;
};

/**
 * @class ScrollingLayerSnapshot
 * @brief Snapshot of a static background that survives a scrolling camera.
 *
 * `StaticLayerSnapshot` caches exactly one framebuffer and its contract says
 * "invalidate it whenever the camera moves": it has no margin, so any scroll
 * throws the whole cache away and the scene redraws every tile again. That
 * makes it useless for the case it looks like it should solve -- a
 * pixel-scrolling room whose background holds still in world space.
 *
 * This class caches a view PLUS a margin on each axis. The buffer represents
 * the world rectangle `[origin - margin, origin + view + margin)`, one byte per
 * pixel, in the same 8bpp logical format as the framebuffer. A frame whose
 * camera delta stays inside that margin is a row copy out of the buffer instead
 * of a full background redraw; a delta of exactly `margin + 1` triggers
 * `recenter()`, which slides the buffer instead of recapturing it.
 *
 * ### What it costs, stated plainly
 *
 * `(viewWidth + 2 * marginX) * (viewHeight + 2 * marginY)` bytes of internal
 * DRAM, reserved once in `Scene::init()`. At 128x128 with the recommended
 * margin of 16 that is 25,600 B against the 16,384 B framebuffer. The ESP32
 * classic at 320x240 cannot serve it at all: no contiguous block that size
 * survives `Engine::init()`, so there `allocate...` returns false and the scene
 * keeps drawing normally.
 *
 * ### Margins are explicit, and that is deliberate
 *
 * The margin is a parameter of the allocation, not a build flag and not a
 * `constexpr` the engine fixes for every game. Build flags decide feature
 * INCLUSION; buffer sizes are reserved where the size is known, exactly as the
 * sibling caches do. `kRecommendedMargin` is the class's recommendation for a
 * caller that has no better idea, and costs nothing if unused.
 *
 * ### One snapshot mechanism per scene
 *
 * This, `StaticLayerSnapshot` and `StaticTilemapLayerCache` all cache the same
 * framebuffer and all suppress the same `beginFrame` clear. They are
 * alternatives, never complements: two frame-sized buffers do not fit on the
 * targets this engine runs on.
 *
 * ### What the caller must invalidate, because the class cannot see it
 *
 * The buffer holds 8bpp palette indices, so anything that changes what the same
 * world coordinate would draw makes it stale, and the class cannot detect any of
 * it:
 *
 * - a palette change after the capture (C3);
 * - a `runtimeMask` change that hides or reveals tiles (C5);
 * - an animated tile stepping inside the captured region (C4);
 * - a scene change, i.e. a different static layer (C6).
 *
 * `invalidate()` is the exit for all four: the next restore() reports cold and
 * the caller redraws and captures. The class deliberately does not try to
 * detect them -- it has no idea what it is holding. What it does detect on its
 * own is geometry: a logical resolution change since allocation makes
 * capture()/restore()/recenter() refuse, and a camera delta outside the margin
 * makes restore() refuse so the caller recenters or recaptures.
 *
 * ### Usage
 *
 * @code
 * // Scene::init() -- never in the game loop.
 * if (!scrolling_.allocateForRenderer(renderer, ScrollingLayerSnapshot::kRecommendedMargin,
 *                                    ScrollingLayerSnapshot::kRecommendedMargin)) {
 *     // Out of memory or unsupported driver: draw normally, every call below
 *     // keeps reporting false.
 * }
 *
 * // Per frame, after beginFrame(), before anything dynamic. The scene declares
 * // `static void drawStaticLayers(void* user, Renderer& renderer);`.
 * const int camX = -renderer.getXOffset();
 * const int camY = -renderer.getYOffset();
 * if (!scrolling_.restore(renderer, camX, camY)) {
 *     if (!scrolling_.recenter(renderer, camX, camY, {this, &Scene::drawStaticLayers})) {
 *         scrolling_.capture(renderer, camX, camY, {this, &Scene::drawStaticLayers});
 *     }
 * }
 * @endcode
 *
 * With the flag off every method is a no-op that returns false, so callers
 * compile and behave exactly as they did before; `--gc-sections` drops the real
 * implementation from the binary when nothing allocates one.
 */
class ScrollingLayerSnapshot {
public:
    /**
     * @brief Margin the class recommends for a caller with no measured budget.
     *
     * 16 px of slack per axis costs 25,600 B at a 128x128 view, which is the
     * board where the full buffer was measured to fit. Larger margins buy more
     * frames between recaptures and cost linearly; a game that knows its camera
     * speed can do better, and one that needs the last bytes should pass a
     * smaller margin explicitly.
     */
    static constexpr uint16_t kRecommendedMargin = 16;

    ScrollingLayerSnapshot() = default;

    /** Releases the buffer and marks the snapshot invalid. */
    void clear();

    /**
     * @brief Reserves the view plus its margin on each axis.
     *
     * Call from `Scene::init()`, never from the game loop. The buffer holds
     * `(viewWidth + 2 * marginX) * (viewHeight + 2 * marginY)` bytes and
     * describes the world rectangle centred on the first capture.
     *
     * A margin of 0 on ONE axis is legal and gives the horizontal- or
     * vertical-only mode; 0 on BOTH axes is rejected, because then the buffer
     * is the framebuffer and `StaticLayerSnapshot` already covers it. A negative
     * margin is rejected. Each margin must also stay within half its axis: the
     * cold capture is drawn in view-sized panels, which only tiles the buffer
     * while `margin <= view / 2`.
     *
     * Re-allocating for the size already held keeps the buffer and only drops
     * its contents, because handing memory back to the allocator mid-scene is
     * the one failure a game cannot recover from on a fragmented heap. A
     * different size takes the real reallocation path.
     *
     * @param viewWidth  Logical view width in pixels, must be > 0.
     * @param viewHeight Logical view height in pixels, must be > 0.
     * @param marginX    Horizontal slack in pixels; 0 <= marginX <= viewWidth / 2.
     * @param marginY    Vertical slack in pixels; 0 <= marginY <= viewHeight / 2.
     * @return false if the geometry is invalid or `std::malloc` failed. On
     *         failure the object owns nothing and `isValid()` says so; the
     *         caller then draws every frame as it did before.
     */
    [[nodiscard]] bool allocateForLogicalSize(int viewWidth, int viewHeight, int marginX,
                                             int marginY);

    /**
     * @brief Same as allocateForLogicalSize(renderer logical size, margins).
     * @param renderer Renderer whose logical view sizes the buffer.
     * @param marginX  Horizontal slack in pixels.
     * @param marginY  Vertical slack in pixels.
     * @return false on invalid geometry or allocation failure.
     */
    [[nodiscard]] bool allocateForRenderer(const Renderer& renderer, int marginX,
                                           int marginY);

    /** Forces the next restore() to report "cold" so the caller redraws. */
    void invalidate();

    /** True when a capture() has happened and no invalidate() has since. */
    [[nodiscard]] bool isValid() const;

    /**
     * @brief Bytes the last successful allocation reserved; 0 when none.
     *
     * Exposed because this buffer is a DRAM budget line on a target where the
     * framebuffer itself is one, and a scene sizing it against measured headroom
     * has to be able to state what it got. Not the byte count of a capture.
     *
     * @return Reserved byte count, or 0 when no buffer is held.
     */
    [[nodiscard]] std::size_t reservedByteCount() const;

    /**
     * @brief Captures the static layers for the view anchored at (cameraX, cameraY).
     *
     * Draws the buffer in view-sized panels -- `ceil(Sw / W) × ceil(Sh / H)`,
     * at most 2×2 because a margin is at most half its axis -- each one at the
     * display offset that puts that panel's world origin at logical (0,0). The
     * logical framebuffer is cleared before each panel so a background that
     * only partially covers the view still lands in the buffer the way a fresh
     * frame would show it.
     *
     * On return the VIEW is on the framebuffer and marked in the current dirty
     * grid, so the caller can capture before drawing anything dynamic and needs
     * no repair step. The incoming display offset is restored first, which is
     * what makes the caller's next draw land where it expected.
     *
     * Requires a driver that exposes an 8bpp logical framebuffer (C9) and a
     * renderer logical size equal to the one the buffer was allocated for; a
     * resolution change since allocation reports false rather than copying
     * across mismatched strides.
     *
     * @param renderer Renderer that draws the static layers.
     * @param cameraX  World X of the view's top-left corner.
     * @param cameraY  World Y of the view's top-left corner.
     * @param ctx      Callback that draws the static layers in world space.
     * @return false when the snapshot is not allocated, the callback is null,
     *         the driver exposes no 8bpp framebuffer, or the logical size
     *         changed since allocation. The framebuffer is untouched in that
     *         case, so the caller can draw normally.
     */
    [[nodiscard]] bool capture(Renderer& renderer, int cameraX, int cameraY,
                               const ScrollingLayerDrawContext& ctx);

    /**
     * @brief True when restore() can serve this camera position.
     *
     * Requires a valid capture and a delta inside the margin on each axis; a
     * delta of exactly `margin` is in range, `margin + 1` is not, and delta 0
     * is the ordinary case where the camera did not move.
     *
     * @param cameraX World X of the view's top-left corner.
     * @param cameraY World Y of the view's top-left corner.
     * @return true when the snapped view sits inside the buffer.
     */
    [[nodiscard]] bool canRestore(int cameraX, int cameraY) const;

    /**
     * @brief Copies the view out of the buffer and marks what it repainted.
     *
     * Row copy from the buffer's `(marginX + dx, marginY + dy)` to the logical
     * framebuffer, where `dx`/`dy` are the camera delta since the capture. The
     * whole view is marked in the current dirty grid, because those bytes were
     * written outside every draw path and the present would otherwise skip them.
     *
     * @param renderer Renderer whose framebuffer receives the view.
     * @param cameraX  World X of the view's top-left corner.
     * @param cameraY  World Y of the view's top-left corner.
     * @return false when there is no capture, the delta exceeds the margin, or
     *         the logical size changed since allocation -- the caller's signal
     *         to recenter or redraw and capture. The framebuffer is left
     *         untouched on that path.
     */
    [[nodiscard]] bool restore(Renderer& renderer, int cameraX, int cameraY);

    /**
     * @brief Slides the buffer by the camera delta and redraws the exposed strip.
     *
     * The middle speed between restore() and capture(), for the case the margin
     * cannot serve: the buffer content is moved with `memmove` (per row for the
     * horizontal delta, then as whole rows for the vertical one), the anchor
     * moves to the new camera, and only the newly exposed strip is drawn.
     *
     * The whole exposed strip is redrawn -- `|dx|` buffer columns and `|dy|`
     * buffer rows, not the narrower `|dx| - margin` the view alone needs. The
     * new margin is exactly those outer columns and rows, and a later restore()
     * inside that margin reads them; leaving them stale would return garbage
     * that no frame ever showed. The cost is one view-sized callback draw per
     * strip panel: the strip is taller (or wider) than the view, so it tiles,
     * at most two panels per axis and four on the diagonal, where the corner is
     * drawn twice.
     *
     * Domain: false when restore() already covers the delta (`|dx| <= marginX &&
     * |dy| <= marginY`) and false when it is beyond a capture (`|dx| > 2 *
     * marginX` or `|dy| > 2 * marginY`). On false the buffer, the framebuffer and
     * the caller's display offset are untouched.
     *
     * On success the view is on the framebuffer and marked in the current dirty
     * grid, exactly like capture(), and the caller's display offset is restored.
     *
     * @param renderer Renderer that redraws the exposed strip.
     * @param cameraX  World X of the view's top-left corner.
     * @param cameraY  World Y of the view's top-left corner.
     * @param ctx      Callback that draws the static layers in world space.
     * @return false when there is no capture, the delta belongs to restore() or
     *         to capture(), or the callback is null / the renderer is unusable.
     */
    [[nodiscard]] bool recenter(Renderer& renderer, int cameraX, int cameraY,
                                const ScrollingLayerDrawContext& ctx);

    /**
     * @brief Tells the renderer it may skip its own clear this frame.
     *
     * Call from `Scene::adviseFramebufferBeforeBeginFrame`, before
     * `Renderer::beginFrame`. The clear is suppressed only when restore() will
     * cover the whole view at this camera, which is precisely canRestore() with
     * a usable renderer: on any other frame the caller redraws from scratch and
     * still needs the clear. Harmless to skip -- the result is a redundant
     * clear, not a wrong frame.
     *
     * @param renderer Renderer receiving the advice.
     * @param cameraX  World X of the view's top-left corner.
     * @param cameraY  World Y of the view's top-left corner.
     */
    void adviseFramebufferBeforeBeginFrame(Renderer& renderer, int cameraX, int cameraY) const;

private:
#if PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    /** std::malloc / std::free -- STYLE_GUIDE forbids operator new; avoid game-loop alloc. */
    struct SnapshotBufferDeleter {
        void operator()(uint8_t* p) const noexcept {
            std::free(p);
        }
    };

    std::unique_ptr<uint8_t, SnapshotBufferDeleter> snapshotBytes;
    std::size_t snapshotByteCount = 0;
    /// Buffer geometry, recorded at allocation for the row copies: the view size
    /// cannot be recovered from the stride without knowing how the margin was
    /// split. Margins are stored as int because the public API takes int and a
    /// validated margin is never negative -- no truncating conversion anywhere.
    std::size_t bufferStride = 0;
    std::size_t bufferRows = 0;
    int bufferMarginX = 0;
    int bufferMarginY = 0;

    /// Camera anchor of the stored capture. Meaningful only while captured.
    int captureCameraX = 0;
    int captureCameraY = 0;

    /// True once capture() has succeeded and until invalidate()/clear()/realloc.
    /// This is the whole of isValid(): a capture is the only thing that can make
    /// a snapshot restorable, so `valid` and `captured` are one state, not two.
    bool captured = false;

    /**
     * @brief True when the buffer and the renderer still agree.
     *
     * Buffer held, driver exposes the 8bpp logical framebuffer (C9), and the
     * renderer's logical view still matches the one the buffer was allocated
     * for (C2). A mismatch means every stride would be wrong, so callers must
     * report "unavailable" instead of copying across it.
     */
    [[nodiscard]] bool usable(Renderer& renderer) const;

    /**
     * @brief Draws a world rectangle through the callback and copies it into
     *        the buffer.
     *
     * Tiles the rectangle with view-sized panels, because one callback draw can
     * never paint more than one view: the buffer is wider and taller than the
     * view whenever a margin is non-zero. Used by capture() for the whole buffer
     * and by recenter() for the exposed strips.
     *
     * @param renderer Renderer used for the draw.
     * @param ctx      Callback that draws in world space.
     * @param worldX   World X of the rectangle's top-left corner.
     * @param worldY   World Y of the rectangle's top-left corner.
     * @param width    Rectangle width in pixels, > 0.
     * @param height   Rectangle height in pixels, > 0.
     * @param bufferX  Buffer column the rectangle's left edge maps to.
     * @param bufferY  Buffer row the rectangle's top edge maps to.
     */
    void drawWorldRectIntoBuffer(Renderer& renderer, const ScrollingLayerDrawContext& ctx,
                                 int worldX, int worldY, int width, int height, int bufferX,
                                 int bufferY);

    /// Leaves the stored view on the framebuffer: it is what the caller's frame
    /// would have shown, and capture()/recenter() both promise it.
    void copyViewToFramebuffer(uint8_t* fb8, int viewW, int viewH) const;
#endif
};

}  // namespace pixelroot32::graphics
