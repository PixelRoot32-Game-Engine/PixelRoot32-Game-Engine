/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 *
 * ScrollingLayerSnapshot: the scroll-aware sibling of StaticLayerSnapshot.
 * Where that one caches exactly the framebuffer and must be invalidated on every
 * camera move, this one caches a view plus a margin on each axis, so an entire
 * scene can scroll for up to `margin` pixels before anything has to be redrawn.
 *
 * This suite pins the T2 surface only: the flag, the allocation geometry and
 * the public dirty-mark entry the class will use to declare what it repainted.
 * capture()/restore()/recenter() are still deliberate stubs, and their
 * "returns false" contract is asserted here so T3/T4 cannot change it by
 * accident -- those tests must be rewritten when the real bodies land.
 *
 * Everything is observed through public API only: return values, the reserved
 * byte count a scene budgets against, and the renderer's own dirty-grid effect
 * (via beginFrame() + restoreDirtyCellsFromSnapshot(), the public pair that
 * replays exactly the cells a mark covered). No test reads class internals.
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

    Harness() {
        auto owned = std::make_unique<MockDrawSurface>();
        mock = owned.get();
        mock->setSpriteBuffer(gFrameBuffer, sizeof(gFrameBuffer));
        mock->enableSpriteBuffer(true);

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

/// T2 ships capture/restore/recenter as stubs. Pinning "false" here is the
/// point: T3/T4 have to rewrite this test when they make the calls real, so the
/// change is deliberate instead of silent.
void test_capture_restore_and_recenter_are_stubs(void) {
    Harness h;
    ScrollingLayerSnapshot snapshot;

    // Even with a correctly sized buffer and a driver that exposes 8bpp, no
    // capture exists yet, so nothing may claim to be restorable.
    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, 16, 16));
    TEST_ASSERT_FALSE(snapshot.capture(*h.renderer, 100, 100));
    TEST_ASSERT_FALSE(snapshot.canRestore(100, 100));
    TEST_ASSERT_FALSE(snapshot.restore(*h.renderer, 100, 100));
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, 100, 100));
    TEST_ASSERT_FALSE(snapshot.isValid());

    // An unallocated snapshot reports the same, and the advice hook is
    // callable without disturbing anything.
    ScrollingLayerSnapshot empty;
    TEST_ASSERT_FALSE(empty.capture(*h.renderer, 0, 0));
    TEST_ASSERT_FALSE(empty.restore(*h.renderer, 0, 0));
    TEST_ASSERT_FALSE(empty.recenter(*h.renderer, 0, 0));
    TEST_ASSERT_FALSE(empty.canRestore(0, 0));
    empty.adviseFramebufferBeforeBeginFrame(*h.renderer);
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
    TEST_ASSERT_FALSE(snapshot.capture(*h.renderer, 0, 0));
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
    RUN_TEST(test_capture_restore_and_recenter_are_stubs);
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
