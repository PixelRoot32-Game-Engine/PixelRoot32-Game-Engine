/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 *
 * ScrollingLayerSnapshot: the scroll-aware sibling of StaticLayerSnapshot.
 * Where that one caches exactly the framebuffer and must be invalidated on every
 * camera move, this one caches a view plus a margin on each axis, so an entire
 * scene can scroll for up to `margin` pixels before anything has to be redrawn.
 *
 * This suite covers the T2 surface (flag, allocation geometry, public
 * dirty-mark entry) and the T3 bodies: capture() fills the buffer by drawing
 * view-sized panels and leaves the captured view on the framebuffer, restore()
 * row-copies it back for any camera delta inside the margin. recenter() and the
 * advice hook are still T4 stubs and say so.
 *
 * Everything is observed through public API only: return values, the reserved
 * byte count a scene budgets against, the framebuffer bytes themselves compared
 * against a reference render of the same world, and the renderer's own
 * dirty-grid effect (via beginFrame() + restoreDirtyCellsFromSnapshot(), the
 * public pair that replays exactly the cells a mark covered). No test reads
 * class internals.
 */

#include <unity.h>

#include "../test_config.h"
#include "graphics/DisplayConfig.h"
#include "graphics/Renderer.h"
#include "graphics/ScrollingLayerSnapshot.h"
#include "../mocks/MockDrawSurface.h"

#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>

using namespace pixelroot32::graphics;

namespace {

constexpr int kFbWidth = 32;
constexpr int kFbHeight = 32;
constexpr std::size_t kFbBytes = static_cast<std::size_t>(kFbWidth) * kFbHeight;

uint8_t gFrameBuffer[kFbBytes];

/// Owns a Renderer whose draw surface exposes gFrameBuffer as its 8bpp buffer.
struct Harness {
    std::unique_ptr<Renderer> renderer;
    MockDrawSurface* mock = nullptr;

    explicit Harness(bool exposeSpriteBuffer = true) {
        auto owned = std::make_unique<MockDrawSurface>();
        mock = owned.get();
        mock->setSpriteBuffer(gFrameBuffer, sizeof(gFrameBuffer));
        mock->enableSpriteBuffer(exposeSpriteBuffer);

        DisplayConfig config =
            PIXELROOT32_CUSTOM_DISPLAY(owned.release(), kFbWidth, kFbHeight);
        renderer = std::make_unique<Renderer>(std::move(config));
        renderer->init();
    }
};

#if PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT

/// Two values no code path in this suite produces by accident, so "this cell
/// was repainted" is never confused with "this cell was left alone".
constexpr uint8_t kSurvivor = 0x11u;
constexpr uint8_t kSentinel = 0xAAu;

uint8_t fbAt(int x, int y) {
    return gFrameBuffer[y * kFbWidth + x];
}

/// Marks `rect` through the public entry, then replays the mark to the
/// framebuffer through the renderer's own selective-restore path.
///
/// beginFrame() is what turns "marked this frame" into "the cells this frame
/// must blank and the snapshot may repaint": it swaps the current grid into the
/// previous one, blanks exactly those cells, and then restoreDirtyCellsFromSnapshot
/// copies the sentinel into them. A mark that never landed shows up as a cell
/// that keeps kSurvivor.
bool replayMarks(Renderer& renderer, int x, int y, int w, int h) {
    std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));
    renderer.beginFrame();
    renderer.markScrollingSnapshotRect(x, y, w, h);
    renderer.beginFrame();

    static uint8_t sentinel[kFbBytes];
    std::memset(sentinel, kSentinel, sizeof(sentinel));
    return renderer.restoreDirtyCellsFromSnapshot(sentinel);
}

/// The oracle: a second renderer with its own framebuffer, so a frame produced
/// by capture()/restore() can be compared byte for byte against the frame the
/// same layers would draw directly.
struct Oracle {
    uint8_t framebuffer[kFbBytes] = {};
    std::unique_ptr<Renderer> renderer;

    Oracle() {
        auto owned = std::make_unique<MockDrawSurface>();
        owned->setSpriteBuffer(framebuffer, sizeof(framebuffer));
        owned->enableSpriteBuffer(true);

        DisplayConfig config =
            PIXELROOT32_CUSTOM_DISPLAY(owned.release(), kFbWidth, kFbHeight);
        renderer = std::make_unique<Renderer>(std::move(config));
        renderer->init();
    }
};

/// Pattern cell size in pixels: one solid square per world cell of 8x8.
constexpr int kPatternCell = 8;

/// Floor division by the cell size, so the pattern is well defined at negative
/// world coordinates (the camera anchor in the tests can be anything).
int floorDivCell(int v) {
    return v >= 0 ? v / kPatternCell : -((-v + kPatternCell - 1) / kPatternCell);
}

/// Byte value for a world cell, derived from the cell's own coordinates.
///
/// Two properties matter: never 0 (0 is the engine's clear value, so "drawn"
/// and "cleared" must not collide), and any whole-cell shift changes the value
/// (an offset error of 8 px must not reproduce the same picture). A 1 px shift
/// still moves the cell boundaries, which is why a delta of 1 is detectable
/// too.
uint8_t patternValue(int worldX, int worldY) {
    const int cellX = floorDivCell(worldX);
    const int cellY = floorDivCell(worldY);
    return static_cast<uint8_t>(1 + ((cellX * 7 + cellY * 3) & 0x7F));
}

/// The static-layer callback: paints the world-space pattern for whatever
/// display offset the renderer currently carries.
///
/// It writes the 8bpp logical buffer directly because MockDrawSurface's shape
/// primitives only record calls: a rectangle drawn through the renderer would
/// leave the framebuffer untouched and every parity assertion below would
/// compare zeros with zeros. Reading `getXOffset()/getYOffset()` is exactly the
/// part of the contract capture() owns, so the test still exercises it.
void drawWorldPattern(void* user, Renderer& renderer) {
    (void)user;
    uint8_t* fb = renderer.getDrawSurface().getSpriteBuffer();
    if (fb == nullptr) {
        return;
    }
    const int w = renderer.getLogicalWidth();
    const int h = renderer.getLogicalHeight();
    // Drawing world coordinate `wl` lands at `wl + offset`, so the world
    // coordinate under logical 0 is the negated offset.
    const int originX = -renderer.getXOffset();
    const int originY = -renderer.getYOffset();
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            fb[y * w + x] = patternValue(originX + x, originY + y);
        }
    }
}

/// Reference frame: what a full redraw of the scene at this camera looks like.
void drawReference(Oracle& oracle, int camX, int camY) {
    std::memset(oracle.framebuffer, 0, sizeof(oracle.framebuffer));
    oracle.renderer->setDisplayOffset(-camX, -camY);
    drawWorldPattern(nullptr, *oracle.renderer);
}

/// The same pattern, but drawn only left of a world-space cut: everything at or
/// beyond it is left at the clear value. That is what makes the per-panel clear
/// observable -- a panel the callback does not cover must not inherit the
/// previous panel's pixels.
void drawWorldPatternCut(void* user, Renderer& renderer) {
    const int cut = *static_cast<int*>(user);
    uint8_t* fb = renderer.getDrawSurface().getSpriteBuffer();
    if (fb == nullptr) {
        return;
    }
    const int w = renderer.getLogicalWidth();
    const int h = renderer.getLogicalHeight();
    const int originX = -renderer.getXOffset();
    const int originY = -renderer.getYOffset();
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int worldX = originX + x;
            if (worldX < cut) {
                fb[y * w + x] = patternValue(worldX, originY + y);
            }
            // Else leave the per-panel clear value (0) untouched.
        }
    }
}

/// Reference for the cut pattern: the same callback at the same camera.
void drawReferenceCut(Oracle& oracle, int camX, int camY, int cut) {
    std::memset(oracle.framebuffer, 0, sizeof(oracle.framebuffer));
    oracle.renderer->setDisplayOffset(-camX, -camY);
    drawWorldPatternCut(&cut, *oracle.renderer);
}

/// Byte-for-byte comparison of the harness framebuffer against a reference,
/// reporting the first mismatch with coordinates so a failure names the offset
/// error instead of an index.
void assertFrameEquals(const uint8_t* expected, const char* what) {
    for (int y = 0; y < kFbHeight; ++y) {
        for (int x = 0; x < kFbWidth; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * kFbWidth + x;
            if (gFrameBuffer[i] == expected[i]) {
                continue;
            }
            char msg[128];
            std::snprintf(msg, sizeof(msg),
                          "%s: mismatch at (%d,%d) got 0x%02X want 0x%02X", what, x, y,
                          static_cast<unsigned>(gFrameBuffer[i]),
                          static_cast<unsigned>(expected[i]));
            TEST_FAIL_MESSAGE(msg);
            return;
        }
    }
}

/// A renderer whose logical view (16x16) is smaller than the one the snapshot
/// was allocated for, with its own framebuffer. Used to prove that a logical
/// resolution change since allocation is refused instead of copied across.
struct SmallHarness {
    uint8_t framebuffer[16 * 16] = {};
    std::unique_ptr<Renderer> renderer;

    SmallHarness() {
        auto owned = std::make_unique<MockDrawSurface>();
        owned->setSpriteBuffer(framebuffer, sizeof(framebuffer));
        owned->enableSpriteBuffer(true);

        DisplayConfig config = PIXELROOT32_CUSTOM_DISPLAY(owned.release(), 16, 16);
        renderer = std::make_unique<Renderer>(std::move(config));
        renderer->init();
    }
};

#endif  // PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT

}  // namespace

void setUp(void) {
    std::memset(gFrameBuffer, 0, sizeof(gFrameBuffer));
}

void tearDown(void) {}

#if PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT

void test_recommended_margin_is_16(void) {
    // 16 is the design's recommendation: the buffer grows by 2*margin per axis,
    // so a 128x128 view costs 25,600 B at 16 against 16,384 B at 0.
    TEST_ASSERT_EQUAL_UINT16(16, ScrollingLayerSnapshot::kRecommendedMargin);
}

/// 128x128 with a 16 px margin is the S3 reference case from the design: the
/// buffer is 160x160 and the reserving scene must be able to budget exactly
/// 25,600 B for it.
void test_allocate_reserves_margin_padded_geometry(void) {
    ScrollingLayerSnapshot snapshot;

    TEST_ASSERT_TRUE(snapshot.allocateForLogicalSize(128, 128, 16, 16));
    TEST_ASSERT_EQUAL_UINT32(160u * 160u, snapshot.reservedByteCount());
    // Reserved is not captured: nothing may restore until capture() has run.
    TEST_ASSERT_FALSE(snapshot.isValid());
}

void test_allocate_rejects_zero_margins_on_both_axes(void) {
    ScrollingLayerSnapshot snapshot;

    // Without a margin on either axis the buffer IS the framebuffer, which is
    // StaticLayerSnapshot's job; there is nothing to scroll into.
    TEST_ASSERT_FALSE(snapshot.allocateForLogicalSize(128, 128, 0, 0));
    TEST_ASSERT_EQUAL_UINT32(0u, snapshot.reservedByteCount());
    TEST_ASSERT_FALSE(snapshot.isValid());
}

void test_allocate_accepts_zero_margin_on_one_axis(void) {
    ScrollingLayerSnapshot snapshot;

    // A margin on ONE axis is the documented horizontal/vertical-only mode and
    // must remain legal; the buffer then grows on that axis alone.
    TEST_ASSERT_TRUE(snapshot.allocateForLogicalSize(128, 128, 16, 0));
    TEST_ASSERT_EQUAL_UINT32(160u * 128u, snapshot.reservedByteCount());
}

void test_allocate_rejects_negative_margins(void) {
    ScrollingLayerSnapshot snapshot;

    // Negative slack would shrink the buffer below the view; the int API makes
    // it expressible, so it has to be rejected instead of wrapping into a huge
    // unsigned margin.
    TEST_ASSERT_FALSE(snapshot.allocateForLogicalSize(128, 128, -1, 16));
    TEST_ASSERT_FALSE(snapshot.allocateForLogicalSize(128, 128, 16, -1));
    TEST_ASSERT_EQUAL_UINT32(0u, snapshot.reservedByteCount());
    TEST_ASSERT_FALSE(snapshot.isValid());
}

void test_allocate_rejects_margin_beyond_half_the_view(void) {
    ScrollingLayerSnapshot snapshot;

    // The cold capture needs two panels per axis, which only holds while
    // margin <= view/2. The boundary itself is legal.
    TEST_ASSERT_FALSE(snapshot.allocateForLogicalSize(128, 128, 65, 16));
    TEST_ASSERT_FALSE(snapshot.allocateForLogicalSize(128, 128, 16, 65));
    TEST_ASSERT_FALSE(snapshot.isValid());
    TEST_ASSERT_EQUAL_UINT32(0u, snapshot.reservedByteCount());

    TEST_ASSERT_TRUE(snapshot.allocateForLogicalSize(128, 128, 64, 64));
    TEST_ASSERT_EQUAL_UINT32(256u * 256u, snapshot.reservedByteCount());
}

void test_allocate_rejects_non_positive_view(void) {
    ScrollingLayerSnapshot snapshot;

    TEST_ASSERT_FALSE(snapshot.allocateForLogicalSize(0, 128, 16, 16));
    TEST_ASSERT_FALSE(snapshot.allocateForLogicalSize(128, 0, 16, 16));
    TEST_ASSERT_FALSE(snapshot.allocateForLogicalSize(-32, 128, 16, 16));
    TEST_ASSERT_FALSE(snapshot.allocateForLogicalSize(128, -32, 16, 16));
    TEST_ASSERT_EQUAL_UINT32(0u, snapshot.reservedByteCount());
    TEST_ASSERT_FALSE(snapshot.isValid());
}

/// A request no allocator can serve must degrade to false and leave the object
/// holding nothing -- the caller then draws as it always did.
void test_allocate_rejects_unservable_request(void) {
    ScrollingLayerSnapshot snapshot;

    TEST_ASSERT_TRUE(snapshot.allocateForLogicalSize(64, 64, 8, 8));

    // 2^30 per axis lands the product near 2^60 bytes: past the 47-bit user
    // address space on x86-64 and past the 32-bit size_t that would overflow
    // the multiplication on the ESP32 target. Neither host can hand it back.
    TEST_ASSERT_FALSE(snapshot.allocateForLogicalSize(1 << 30, 1 << 30, 16, 16));

    // Whatever the previous allocation was, it is gone: the old buffer is
    // released before the new request so the validity flag cannot outlive it.
    TEST_ASSERT_EQUAL_UINT32(0u, snapshot.reservedByteCount());
    TEST_ASSERT_FALSE(snapshot.isValid());
}

/// Re-allocating the same geometry keeps the buffer and drops its contents;
/// handing memory back to the allocator mid-scene is the one failure mode a
/// game cannot recover from on a fragmented heap.
void test_same_size_reallocation_keeps_buffer_and_invalidates(void) {
    ScrollingLayerSnapshot snapshot;

    TEST_ASSERT_TRUE(snapshot.allocateForLogicalSize(128, 128, 16, 16));
    const std::size_t first = snapshot.reservedByteCount();
    TEST_ASSERT_EQUAL_UINT32(160u * 160u, first);

    TEST_ASSERT_TRUE(snapshot.allocateForLogicalSize(128, 128, 16, 16));
    TEST_ASSERT_EQUAL_UINT32(first, snapshot.reservedByteCount());
    TEST_ASSERT_FALSE(snapshot.isValid());
}

/** S2: a one-pixel axis can only allocate through the other axis' margin. */
void test_allocate_single_pixel_axis_requires_the_other_margin(void) {
    ScrollingLayerSnapshot s;
    TEST_ASSERT_FALSE(s.allocateForLogicalSize(1, 1, 0, 0));
    TEST_ASSERT_TRUE(s.allocateForLogicalSize(1, 10, 0, 5));
    TEST_ASSERT_EQUAL_UINT32(20u, s.reservedByteCount());
    TEST_ASSERT_FALSE(s.allocateForLogicalSize(2, 10, 2, 5));  // 2 > 2/2
    TEST_ASSERT_TRUE(s.allocateForLogicalSize(2, 10, 1, 5));   // 1 == 2/2
    TEST_ASSERT_EQUAL_UINT32(4u * 20u, s.reservedByteCount());
}

/** S2: a different geometry takes the real reallocation path. */
void test_allocate_different_size_reallocates(void) {
    ScrollingLayerSnapshot s;
    TEST_ASSERT_TRUE(s.allocateForLogicalSize(64, 64, 8, 8));
    TEST_ASSERT_EQUAL_UINT32(80u * 80u, s.reservedByteCount());
    TEST_ASSERT_TRUE(s.allocateForLogicalSize(32, 32, 16, 16));
    TEST_ASSERT_EQUAL_UINT32(64u * 64u, s.reservedByteCount());
    s.invalidate();
    TEST_ASSERT_FALSE(s.isValid());
    TEST_ASSERT_EQUAL_UINT32(64u * 64u, s.reservedByteCount());
}

void test_clear_releases_and_invalidate_only_drops_contents(void) {
    ScrollingLayerSnapshot snapshot;

    TEST_ASSERT_FALSE(snapshot.isValid());
    TEST_ASSERT_EQUAL_UINT32(0u, snapshot.reservedByteCount());

    TEST_ASSERT_TRUE(snapshot.allocateForLogicalSize(64, 64, 8, 8));
    TEST_ASSERT_EQUAL_UINT32(80u * 80u, snapshot.reservedByteCount());

    snapshot.invalidate();
    TEST_ASSERT_FALSE(snapshot.isValid());
    // invalidate() is not clear(): the buffer survives so the scene can capture
    // again at no allocation cost.
    TEST_ASSERT_EQUAL_UINT32(80u * 80u, snapshot.reservedByteCount());

    snapshot.clear();
    TEST_ASSERT_FALSE(snapshot.isValid());
    TEST_ASSERT_EQUAL_UINT32(0u, snapshot.reservedByteCount());

    // A released object must still be re-allocatable, otherwise a scene that
    // resets cannot come back.
    TEST_ASSERT_TRUE(snapshot.allocateForLogicalSize(64, 64, 8, 8));
}

void test_allocate_for_renderer_uses_logical_view(void) {
    Harness h;
    ScrollingLayerSnapshot snapshot;

    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, 16, 16));
    TEST_ASSERT_EQUAL_UINT32(
        static_cast<uint32_t>((kFbWidth + 32) * (kFbHeight + 32)),
        snapshot.reservedByteCount());
    TEST_ASSERT_FALSE(snapshot.isValid());
}

/// T3 made capture() and restore() real. recenter() and the advice hook are
/// still T4 stubs, and no capture means no restore -- both halves pinned here.
void test_recenter_and_advise_remain_stubs(void) {
    Harness h;
    ScrollingLayerSnapshot snapshot;

    // Allocated but never captured: nothing may claim to be restorable.
    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, 16, 16));
    TEST_ASSERT_FALSE(snapshot.isValid());
    TEST_ASSERT_FALSE(snapshot.canRestore(0, 0));
    TEST_ASSERT_FALSE(snapshot.restore(*h.renderer, 0, 0));

    // With a capture in place restore works, but recenter() is still a stub
    // until T4 and must not touch the framebuffer.
    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, 0, 0,
                                      ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    TEST_ASSERT_TRUE(snapshot.isValid());
    TEST_ASSERT_TRUE(snapshot.canRestore(0, 0));
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, 17, 0));
    snapshot.adviseFramebufferBeforeBeginFrame(*h.renderer);
}

/// T16: capture() leaves the VIEW on the framebuffer, not the last panel, and
/// returns the caller's display offset unchanged.
void test_capture_leaves_the_reference_view_and_the_offset(void) {
    Harness h;
    Oracle oracle;
    ScrollingLayerSnapshot snapshot;
    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, 16, 16));

    const int camX = 101;
    const int camY = 57;
    h.renderer->setDisplayOffset(-camX, -camY);

    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, camX, camY,
                                      ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));

    drawReference(oracle, camX, camY);
    assertFrameEquals(oracle.framebuffer, "capture must leave the captured view on the framebuffer");

    TEST_ASSERT_EQUAL_INT(-camX, h.renderer->getXOffset());
    TEST_ASSERT_EQUAL_INT(-camY, h.renderer->getYOffset());
    TEST_ASSERT_TRUE(snapshot.isValid());
}

/// T1: delta 0 is a valid restore, not a special case that falls through to a
/// capture.
void test_restore_delta_zero_matches_reference(void) {
    Harness h;
    Oracle oracle;
    ScrollingLayerSnapshot snapshot;
    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, 16, 16));

    const int camX = -13;
    const int camY = 27;
    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, camX, camY,
                                      ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));

    h.renderer->beginFrame();
    // A frame at that camera: the offset is the caller's, restore must not move it.
    h.renderer->setDisplayOffset(-camX, -camY);
    std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));

    TEST_ASSERT_TRUE(snapshot.restore(*h.renderer, camX, camY));

    drawReference(oracle, camX, camY);
    assertFrameEquals(oracle.framebuffer, "restore at delta 0 must reproduce the reference view");
    TEST_ASSERT_EQUAL_INT(-camX, h.renderer->getXOffset());
    TEST_ASSERT_EQUAL_INT(-camY, h.renderer->getYOffset());
}

/// T2-T4: every delta inside the margin restores, not just the last one of the
/// range, and the same holds per axis and on the diagonal.
void test_restore_deltas_within_margin_match_reference(void) {
    Harness h;
    Oracle oracle;
    ScrollingLayerSnapshot snapshot;
    constexpr int kMargin = 16;
    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, kMargin, kMargin));

    const int camX = 64;
    const int camY = 96;
    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, camX, camY,
                                      ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    h.renderer->beginFrame();

    for (int d = 1; d <= kMargin; ++d) {
        std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));
        TEST_ASSERT_TRUE(snapshot.restore(*h.renderer, camX + d, camY));
        drawReference(oracle, camX + d, camY);
        assertFrameEquals(oracle.framebuffer, "restore must match the reference for +X deltas");

        std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));
        TEST_ASSERT_TRUE(snapshot.restore(*h.renderer, camX, camY + d));
        drawReference(oracle, camX, camY + d);
        assertFrameEquals(oracle.framebuffer, "restore must match the reference for +Y deltas");

        std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));
        TEST_ASSERT_TRUE(snapshot.restore(*h.renderer, camX + d, camY + d));
        drawReference(oracle, camX + d, camY + d);
        assertFrameEquals(oracle.framebuffer, "restore must match the reference on the diagonal");
    }
}

/// T5: one pixel past the margin is outside the buffer, so restore refuses and
/// leaves the framebuffer exactly as it found it.
void test_restore_refuses_a_delta_beyond_the_margin(void) {
    Harness h;
    ScrollingLayerSnapshot snapshot;
    constexpr int kMargin = 16;
    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, kMargin, kMargin));

    const int camX = 40;
    const int camY = 88;
    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, camX, camY,
                                      ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));

    // The boundary is inclusive; one past it is not.
    TEST_ASSERT_TRUE(snapshot.canRestore(camX + kMargin, camY + kMargin));
    TEST_ASSERT_FALSE(snapshot.canRestore(camX + kMargin + 1, camY));
    TEST_ASSERT_FALSE(snapshot.canRestore(camX, camY + kMargin + 1));
    TEST_ASSERT_FALSE(snapshot.canRestore(camX - kMargin - 1, camY));

    std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));
    TEST_ASSERT_FALSE(snapshot.restore(*h.renderer, camX + kMargin + 1, camY));
    TEST_ASSERT_FALSE(snapshot.restore(*h.renderer, camX, camY - kMargin - 1));
    for (std::size_t i = 0; i < kFbBytes; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(kSurvivor, gFrameBuffer[i],
            "a refused restore must leave the framebuffer untouched");
    }
    TEST_ASSERT_EQUAL_INT(0, h.renderer->getXOffset());
    TEST_ASSERT_EQUAL_INT(0, h.renderer->getYOffset());
}

/// T13: restore() writes framebuffer bytes outside every draw path, so the
/// present would skip them unless the whole view is marked. This replays the
/// marks through the public beginFrame() + restoreDirtyCellsFromSnapshot pair,
/// which is blind to the class internals but not to a missing mark.
void test_restore_marks_the_whole_view_in_the_dirty_grid(void) {
    Harness h;
    ScrollingLayerSnapshot snapshot;
    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, 16, 16));

    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, 10, 20,
                                      ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));

    // Consume the capture's marks so only restore()'s are left to observe.
    h.renderer->beginFrame();
    std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));
    TEST_ASSERT_TRUE(snapshot.restore(*h.renderer, 10, 20));

    h.renderer->beginFrame();
    static uint8_t sentinel[kFbBytes];
    std::memset(sentinel, kSentinel, sizeof(sentinel));
    TEST_ASSERT_TRUE_MESSAGE(h.renderer->restoreDirtyCellsFromSnapshot(sentinel),
                             "restore() must mark the view it repainted, or the present skips it");
    for (std::size_t i = 0; i < kFbBytes; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(kSentinel, gFrameBuffer[i],
            "every cell of the restored view must be in the dirty grid");
    }
}

/// A capture it cannot carry out must fail before touching anything, so the
/// caller can still draw the frame itself.
void test_capture_requires_a_callback_and_an_8bpp_framebuffer(void) {
    Harness h;
    ScrollingLayerSnapshot snapshot;
    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, 16, 16));

    TEST_ASSERT_FALSE(snapshot.capture(*h.renderer, 0, 0, ScrollingLayerDrawContext{}));
    TEST_ASSERT_FALSE(snapshot.isValid());
    TEST_ASSERT_FALSE(snapshot.canRestore(0, 0));

    // A driver with no 8bpp logical framebuffer (SDL2/native, C9) degrades the
    // same way, even though the allocation itself still succeeds.
    Harness noFb(/*exposeSpriteBuffer=*/false);
    ScrollingLayerSnapshot other;
    TEST_ASSERT_TRUE(other.allocateForRenderer(*noFb.renderer, 16, 16));
    TEST_ASSERT_FALSE(other.capture(*noFb.renderer, 0, 0,
                                    ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    TEST_ASSERT_FALSE(other.isValid());
}

/// A null callback on an unallocated snapshot is the same failure by a
/// different route: no buffer, no capture, no restore.
void test_capture_without_allocation_reports_false(void) {
    Harness h;
    ScrollingLayerSnapshot snapshot;

    TEST_ASSERT_FALSE(snapshot.capture(*h.renderer, 0, 0,
                                       ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    TEST_ASSERT_FALSE(snapshot.isValid());

    std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));
    TEST_ASSERT_FALSE(snapshot.restore(*h.renderer, 0, 0));
    TEST_ASSERT_EQUAL_UINT8(kSurvivor, gFrameBuffer[0]);
}

/// Covers S3/S4 partial last panel (margin 8 => 48x48 buffer), per-panel clear,
/// and signed deltas -8..8 that the 2x2 full-panel tests never reach.
void test_partial_panels_clear_and_signed_deltas_match_reference(void) {
    Harness h;
    Oracle oracle;
    ScrollingLayerSnapshot snapshot;
    constexpr int kMargin = 8;
    // The cut is drawn from a non-const variable so the callback can take a
    // plain int* without casting away const; the verifier probe used a
    // const_cast for the same effect.
    int cut = 10;
    const int camX = 0;
    const int camY = 0;
    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, kMargin, kMargin));
    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, camX, camY,
                                      ScrollingLayerDrawContext{&cut, &drawWorldPatternCut}));
    drawReferenceCut(oracle, camX, camY, cut);
    assertFrameEquals(oracle.framebuffer, "capture must fill partial panels and clear the rest");

    h.renderer->beginFrame();
    for (int d = -kMargin; d <= kMargin; ++d) {
        std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));
        TEST_ASSERT_TRUE(snapshot.restore(*h.renderer, camX + d, camY));
        drawReferenceCut(oracle, camX + d, camY, cut);
        assertFrameEquals(oracle.framebuffer, "restore must match at every signed X delta");

        std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));
        TEST_ASSERT_TRUE(snapshot.restore(*h.renderer, camX, camY + d));
        drawReferenceCut(oracle, camX, camY + d, cut);
        assertFrameEquals(oracle.framebuffer, "restore must match at every signed Y delta");
    }
}

/// Allocation and the renderer must still agree on the logical size. A renderer
/// that changed resolution since allocation has different strides, so capture
/// and restore both refuse and the renderer's framebuffer is never touched.
void test_capture_and_restore_refuse_a_logical_size_mismatch(void) {
    Harness h;          // 32x32, the view the buffer is allocated for
    SmallHarness small; // 16x16, the changed view
    ScrollingLayerSnapshot snapshot;
    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, 16, 16));

    // Capture against the mismatched renderer fails before writing anything.
    TEST_ASSERT_FALSE(snapshot.capture(*small.renderer, 0, 0,
                                       ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    TEST_ASSERT_FALSE(snapshot.isValid());
    TEST_ASSERT_FALSE(snapshot.canRestore(0, 0));
    TEST_ASSERT_FALSE(snapshot.restore(*small.renderer, 0, 0));

    // And the other direction: a capture taken at the allocated size is still
    // not restorable into a renderer of a different size.
    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, 0, 0,
                                      ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    TEST_ASSERT_TRUE(snapshot.isValid());
    TEST_ASSERT_TRUE(snapshot.canRestore(0, 0));

    std::memset(small.framebuffer, kSurvivor, sizeof(small.framebuffer));
    TEST_ASSERT_FALSE(snapshot.restore(*small.renderer, 0, 0));
    for (std::size_t i = 0; i < sizeof(small.framebuffer); ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(kSurvivor, small.framebuffer[i],
            "a size-mismatched restore must leave the renderer's framebuffer untouched");
    }
}

/// The marker's job is to make the dirty grid cover what the snapshot wrote
/// back; without it the present sends only the cells the movers touched and
/// the panel keeps the previous frame (the §12.13 black-screen failure).
void test_mark_rect_marks_exactly_the_covered_cells(void) {
    Harness h;

    TEST_ASSERT_TRUE(replayMarks(*h.renderer, 0, 0, 16, 16));

    // Cells (0,0)..(1,1) repainted; the rest keeps what it had.
    TEST_ASSERT_EQUAL_UINT8(kSentinel, fbAt(0, 0));
    TEST_ASSERT_EQUAL_UINT8(kSentinel, fbAt(15, 15));
    TEST_ASSERT_EQUAL_UINT8(kSurvivor, fbAt(16, 0));
    TEST_ASSERT_EQUAL_UINT8(kSurvivor, fbAt(0, 16));
    TEST_ASSERT_EQUAL_UINT8(kSurvivor, fbAt(kFbWidth - 1, kFbHeight - 1));

    uint32_t repainted = 0;
    for (std::size_t i = 0; i < kFbBytes; ++i) {
        if (gFrameBuffer[i] == kSentinel) {
            ++repainted;
        }
    }
    TEST_ASSERT_EQUAL_UINT32(16u * 16u, repainted);
}

/// A full-view rectangle is what capture(), restore() and recenter() mark on
/// every path, so it must reach every cell -- not just the first panel.
void test_mark_full_view_rect_covers_every_cell(void) {
    Harness h;

    TEST_ASSERT_TRUE(replayMarks(*h.renderer, 0, 0, kFbWidth, kFbHeight));

    for (std::size_t i = 0; i < kFbBytes; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(
            kSentinel, gFrameBuffer[i],
            "a full-view mark must cover every 8x8 cell of the framebuffer");
    }
}

/// The marker takes logical coordinates, so a rectangle that starts off-view
/// is clipped, not dropped and not wrapped.
void test_mark_rect_clips_to_the_logical_view(void) {
    Harness h;

    TEST_ASSERT_TRUE(replayMarks(*h.renderer, -8, -8, 16, 16));

    // Only the intersection [0,8)x[0,8) is on screen, i.e. cell (0,0).
    TEST_ASSERT_EQUAL_UINT8(kSentinel, fbAt(0, 0));
    TEST_ASSERT_EQUAL_UINT8(kSentinel, fbAt(7, 7));
    TEST_ASSERT_EQUAL_UINT8(kSurvivor, fbAt(8, 0));
    TEST_ASSERT_EQUAL_UINT8(kSurvivor, fbAt(0, 8));
}

/// An empty rectangle has nothing to mark, and a rectangle entirely outside the
/// view must not turn into a mark by clipping to a degenerate one.
void test_mark_empty_or_offscreen_rect_marks_nothing(void) {
    Harness h;

    TEST_ASSERT_FALSE(replayMarks(*h.renderer, 0, 0, 0, 16));
    TEST_ASSERT_FALSE(replayMarks(*h.renderer, 0, 0, -4, 16));

    // Fully off-view: the clipped intersection is empty, so nothing is marked.
    TEST_ASSERT_FALSE(replayMarks(*h.renderer, -40, -40, 16, 16));

    // No mark means beginFrame() took its full-clear path, which reports to the
    // selective restore as "the snapshot cannot cover this frame".
    TEST_ASSERT_EQUAL_UINT8(kSurvivor, fbAt(0, 0));
    TEST_ASSERT_EQUAL_UINT8(kSurvivor, fbAt(kFbWidth - 1, kFbHeight - 1));
}

/** S7: extreme coordinates must not wrap into a mark or crash the clip. */
void test_mark_rect_extreme_coordinates(void) {
    Harness h;
    TEST_ASSERT_FALSE(replayMarks(*h.renderer, INT_MIN, INT_MIN, INT_MAX, INT_MAX));
    TEST_ASSERT_EQUAL_UINT8(kSurvivor, fbAt(0, 0));
    TEST_ASSERT_EQUAL_UINT8(kSurvivor, fbAt(kFbWidth - 1, kFbHeight - 1));
    TEST_ASSERT_FALSE(replayMarks(*h.renderer, INT_MAX, INT_MAX, INT_MAX, INT_MAX));
    TEST_ASSERT_EQUAL_UINT8(kSurvivor, fbAt(0, 0));
}

/** S7: an overhanging rect marks its visible tail only. */
void test_mark_rect_overhang_marks_visible_tail_only(void) {
    Harness h;
    TEST_ASSERT_TRUE(replayMarks(*h.renderer, 30, 30, 100, 100));
    TEST_ASSERT_EQUAL_UINT8(kSentinel, fbAt(31, 31));
    uint32_t repainted = 0;
    for (std::size_t i = 0; i < kFbBytes; ++i) if (gFrameBuffer[i] == kSentinel) ++repainted;
    TEST_ASSERT_EQUAL_UINT32(64u, repainted);
}

#else

void test_snapshot_disabled_degrades_to_no_cache(void) {
    Harness h;
    ScrollingLayerSnapshot snapshot;

    // Flag off: the class still exists so callers compile unchanged, but every
    // entry point reports "unavailable" and the caller draws normally. This is
    // the branch native_test compiles and runs; the flag-on branch below only
    // executes in native_test_scrolling_snapshot.
    TEST_ASSERT_FALSE(snapshot.allocateForLogicalSize(128, 128, 16, 16));
    TEST_ASSERT_FALSE(snapshot.allocateForRenderer(*h.renderer, 16, 16));
    TEST_ASSERT_EQUAL_UINT32(0u, snapshot.reservedByteCount());
    TEST_ASSERT_FALSE(snapshot.isValid());
    // The flag-off body ignores the context entirely and reports unavailable.
    TEST_ASSERT_FALSE(snapshot.capture(*h.renderer, 0, 0, ScrollingLayerDrawContext{}));
    TEST_ASSERT_FALSE(snapshot.restore(*h.renderer, 0, 0));
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, 0, 0));
    TEST_ASSERT_FALSE(snapshot.canRestore(0, 0));
    snapshot.adviseFramebufferBeforeBeginFrame(*h.renderer);
    snapshot.invalidate();
    snapshot.clear();
}

#endif  // PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();

#if PIXELROOT32_ENABLE_SCROLLING_LAYER_SNAPSHOT
    RUN_TEST(test_recommended_margin_is_16);
    RUN_TEST(test_allocate_reserves_margin_padded_geometry);
    RUN_TEST(test_allocate_rejects_zero_margins_on_both_axes);
    RUN_TEST(test_allocate_accepts_zero_margin_on_one_axis);
    RUN_TEST(test_allocate_rejects_negative_margins);
    RUN_TEST(test_allocate_rejects_margin_beyond_half_the_view);
    RUN_TEST(test_allocate_rejects_non_positive_view);
    RUN_TEST(test_allocate_rejects_unservable_request);
    RUN_TEST(test_same_size_reallocation_keeps_buffer_and_invalidates);
    RUN_TEST(test_allocate_single_pixel_axis_requires_the_other_margin);
    RUN_TEST(test_allocate_different_size_reallocates);
    RUN_TEST(test_clear_releases_and_invalidate_only_drops_contents);
    RUN_TEST(test_allocate_for_renderer_uses_logical_view);
    RUN_TEST(test_recenter_and_advise_remain_stubs);
    RUN_TEST(test_capture_leaves_the_reference_view_and_the_offset);
    RUN_TEST(test_restore_delta_zero_matches_reference);
    RUN_TEST(test_restore_deltas_within_margin_match_reference);
    RUN_TEST(test_restore_refuses_a_delta_beyond_the_margin);
    RUN_TEST(test_restore_marks_the_whole_view_in_the_dirty_grid);
    RUN_TEST(test_capture_requires_a_callback_and_an_8bpp_framebuffer);
    RUN_TEST(test_capture_without_allocation_reports_false);
    RUN_TEST(test_partial_panels_clear_and_signed_deltas_match_reference);
    RUN_TEST(test_capture_and_restore_refuse_a_logical_size_mismatch);
    RUN_TEST(test_mark_rect_marks_exactly_the_covered_cells);
    RUN_TEST(test_mark_full_view_rect_covers_every_cell);
    RUN_TEST(test_mark_rect_clips_to_the_logical_view);
    RUN_TEST(test_mark_empty_or_offscreen_rect_marks_nothing);
    RUN_TEST(test_mark_rect_extreme_coordinates);
    RUN_TEST(test_mark_rect_overhang_marks_visible_tail_only);
#else
    RUN_TEST(test_snapshot_disabled_degrades_to_no_cache);
#endif

    return UNITY_END();
}
