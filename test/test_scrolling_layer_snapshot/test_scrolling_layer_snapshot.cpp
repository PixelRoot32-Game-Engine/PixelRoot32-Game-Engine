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
 * dirty-mark entry), the T3 bodies (capture fills the buffer by drawing
 * view-sized panels and leaves the captured view on the framebuffer; restore
 * row-copies it back for any delta inside the margin) and the T4 bodies
 * (recenter slides the buffer and redraws the exposed strip; the advice hook
 * suppresses the clear only on frames restore covers).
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

/// Margin used by the recentre cases: 16 px of slack on a 32x32 view makes a
/// 64x64 buffer, so `2 * margin` still fits the domain and both strips stay
/// inside it.
constexpr int kRecenterMargin = 16;

/// Captures at (camX, camY), then recentres by (dx, dy) with a caller offset in
/// place so the test can see whether recentre put it back.
void captureThenRecenter(ScrollingLayerSnapshot& snapshot, Renderer& renderer, int camX,
                         int camY, int dx, int dy) {
    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(renderer, kRecenterMargin, kRecenterMargin));
    TEST_ASSERT_TRUE(snapshot.capture(renderer, camX, camY,
                                      ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    // A frame boundary between capture and recentre, like a real loop.
    renderer.beginFrame();

    // The caller's own offset is set between the calls; recentre must return it.
    renderer.setDisplayOffset(-4711, 1234);
    std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));
    TEST_ASSERT_TRUE_MESSAGE(
        snapshot.recenter(renderer, camX + dx, camY + dy,
                          ScrollingLayerDrawContext{nullptr, &drawWorldPattern}),
        "recenter must accept a delta inside twice the margin");
}

/// Full recentre round trip for one delta: parity after recentre, the caller's
/// offset preserved, and restore() usable at the new anchor.
void checkRecenterParity(int dx, int dy) {
    Harness h;
    Oracle oracle;
    ScrollingLayerSnapshot snapshot;
    const int camX = 61;
    const int camY = 93;

    captureThenRecenter(snapshot, *h.renderer, camX, camY, dx, dy);

    drawReference(oracle, camX + dx, camY + dy);
    assertFrameEquals(oracle.framebuffer,
                      "recenter must leave the recentred view on the framebuffer");
    TEST_ASSERT_EQUAL_INT(-4711, h.renderer->getXOffset());
    TEST_ASSERT_EQUAL_INT(1234, h.renderer->getYOffset());

    // The new anchor is live: restore() at the new camera is a plain row copy.
    TEST_ASSERT_TRUE(snapshot.canRestore(camX + dx, camY + dy));
    h.renderer->beginFrame();
    std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));
    TEST_ASSERT_TRUE(snapshot.restore(*h.renderer, camX + dx, camY + dy));
    assertFrameEquals(oracle.framebuffer, "restore after recenter must match the reference");
}

/// FNV-1a over a byte range: the probe suite's way of fingerprinting the stored
/// buffer without reading it (see bufferFingerprint).
uint64_t fnv1aHash(const uint8_t* data, std::size_t bytes) {
    uint64_t hash = 1469598103934665603ull;
    for (std::size_t i = 0; i < bytes; ++i) {
        hash ^= data[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

/// Fingerprints the whole buffer through restore(): its four margin corners
/// cover all Sw x Sh buffer pixels, so the hash stands in for reading the
/// private bytes. Returns 0 when any of the four restores refuses.
uint64_t bufferFingerprint(ScrollingLayerSnapshot& snapshot, Renderer& renderer, int camX,
                           int camY) {
    const int offsets[4][2] = {{-kRecenterMargin, -kRecenterMargin},
                               {kRecenterMargin, -kRecenterMargin},
                               {-kRecenterMargin, kRecenterMargin},
                               {kRecenterMargin, kRecenterMargin}};
    uint64_t accumulator = 0;
    for (int i = 0; i < 4; ++i) {
        std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));
        if (!snapshot.restore(renderer, camX + offsets[i][0], camY + offsets[i][1])) {
            return 0;
        }
        accumulator ^=
            fnv1aHash(gFrameBuffer, sizeof(gFrameBuffer)) +
            (static_cast<uint64_t>(i) + 1u) * 0x9E3779B97F4A7C15ull;
    }
    return accumulator;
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

/// A snapshot with no capture is inert: no restore, no recentre, no advice. The
/// capture is the only thing that makes this cache do anything.
void test_no_capture_means_no_restore_no_recenter_no_advice(void) {
    Harness h;
    ScrollingLayerSnapshot snapshot;

    // Allocated but never captured: nothing may claim to be restorable or worth
    // recentring, and the advice must still let the frame clear.
    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, 16, 16));
    TEST_ASSERT_FALSE(snapshot.isValid());
    TEST_ASSERT_FALSE(snapshot.canRestore(0, 0));
    TEST_ASSERT_FALSE(snapshot.restore(*h.renderer, 0, 0));
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, 0, 0,
                                       ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));

    snapshot.adviseFramebufferBeforeBeginFrame(*h.renderer, 0, 0);
    h.renderer->beginFrame();
    static uint8_t probe[kFbBytes];
    std::memset(probe, kSurvivor, sizeof(probe));
    TEST_ASSERT_FALSE_MESSAGE(h.renderer->restoreDirtyCellsFromSnapshot(probe),
                              "without a capture the advice must not suppress the clear");

    // An unallocated snapshot says the same, and stays callable.
    ScrollingLayerSnapshot empty;
    TEST_ASSERT_FALSE(empty.restore(*h.renderer, 0, 0));
    TEST_ASSERT_FALSE(empty.recenter(*h.renderer, 0, 0, ScrollingLayerDrawContext{}));
    empty.adviseFramebufferBeforeBeginFrame(*h.renderer, 0, 0);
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

/// T6-window: the recentre itself, at every magnitude the domain allows on one
/// axis, in both directions.
void test_recenter_single_axis_deltas_match_reference(void) {
    checkRecenterParity(kRecenterMargin + 1, 0);  // M+1: the first recentre
    checkRecenterParity(kRecenterMargin + 2, 0);  // M+2
    checkRecenterParity(2 * kRecenterMargin, 0);  // 2M: the last recentre
    checkRecenterParity(-(kRecenterMargin + 1), 0);
    checkRecenterParity(0, kRecenterMargin + 1);
    checkRecenterParity(0, kRecenterMargin + 2);
    checkRecenterParity(0, 2 * kRecenterMargin);
    checkRecenterParity(0, -(2 * kRecenterMargin));
}

/// Both axes at once: the horizontal strip is slid before the vertical one, and
/// the corner they share is drawn twice.
void test_recenter_diagonal_deltas_match_reference(void) {
    checkRecenterParity(kRecenterMargin + 1, kRecenterMargin + 1);
    checkRecenterParity(-(kRecenterMargin + 1), kRecenterMargin + 2);
}

/// The regression the strip width exists for: the view only needs `|d| - M`
/// columns, but the new margin is the whole `|d|`. Restoring at the far edge of
/// the new margin reads those outermost columns, so a narrow redraw shows up
/// here as stale bytes instead of a wrong-looking but self-consistent frame.
void test_recenter_fills_the_whole_exposed_strip(void) {
    Harness h;
    Oracle oracle;
    ScrollingLayerSnapshot snapshot;
    const int camX = 5;
    const int camY = -9;
    const int delta = kRecenterMargin + 1;
    const int newCamX = camX + delta;
    const int newCamY = camY + delta;

    captureThenRecenter(snapshot, *h.renderer, camX, camY, delta, delta);
    h.renderer->beginFrame();

    const int probes[4][2] = {
        {newCamX - kRecenterMargin, newCamY},
        {newCamX + kRecenterMargin, newCamY},
        {newCamX, newCamY - kRecenterMargin},
        {newCamX, newCamY + kRecenterMargin},
    };
    for (const auto& probe : probes) {
        std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));
        TEST_ASSERT_TRUE(snapshot.restore(*h.renderer, probe[0], probe[1]));
        drawReference(oracle, probe[0], probe[1]);
        assertFrameEquals(oracle.framebuffer,
                          "restore at the far edge of the new margin must match the reference");
    }
}

/// The ends of the domain: inside the margin recentre is not the caller's tool,
/// beyond twice the margin only a capture is. Neither refusal may touch any of
/// the state the caller can see.
void test_recenter_refuses_outside_its_domain(void) {
    Harness h;
    ScrollingLayerSnapshot snapshot;
    const int camX = 20;
    const int camY = 40;

    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, kRecenterMargin, kRecenterMargin));
    // No capture yet.
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, camX, camY,
                                       ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));

    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, camX, camY,
                                      ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    h.renderer->setDisplayOffset(-3, -4);
    std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));

    // restore() covers these, so recentre leaves them alone.
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, camX, camY,
                                        ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, camX + kRecenterMargin,
                                        camY - kRecenterMargin,
                                        ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));

    // Beyond twice the margin the exposed strip is as expensive as a capture.
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, camX + 2 * kRecenterMargin + 1, camY,
                                        ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, camX, camY - (2 * kRecenterMargin + 1),
                                        ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));

    for (std::size_t i = 0; i < kFbBytes; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(kSurvivor, gFrameBuffer[i],
            "a refused recentre must leave the framebuffer untouched");
    }
    TEST_ASSERT_EQUAL_INT(-3, h.renderer->getXOffset());
    TEST_ASSERT_EQUAL_INT(-4, h.renderer->getYOffset());
    // The anchor did not move, so the capture is still the one restore() uses.
    TEST_ASSERT_TRUE(snapshot.canRestore(camX, camY));
}

/// recentre() writes framebuffer bytes outside every draw path, so it owes the
/// present the same full-view mark capture() and restore() do.
void test_recenter_marks_the_whole_view_in_the_dirty_grid(void) {
    Harness h;
    ScrollingLayerSnapshot snapshot;
    const int camX = 12;
    const int camY = 34;

    captureThenRecenter(snapshot, *h.renderer, camX, camY, kRecenterMargin + 1,
                        kRecenterMargin + 1);

    // Consume the recentre marks, then replay whatever is left in the grid.
    h.renderer->beginFrame();
    static uint8_t sentinel[kFbBytes];
    std::memset(sentinel, kSentinel, sizeof(sentinel));
    TEST_ASSERT_TRUE_MESSAGE(h.renderer->restoreDirtyCellsFromSnapshot(sentinel),
                             "recenter() must mark the view it repainted, or the present skips it");
    for (std::size_t i = 0; i < kFbBytes; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(kSentinel, gFrameBuffer[i],
            "every cell of the recentred view must be in the dirty grid");
    }
}

/// The advice is the only reason `restore()` can avoid the clear: it must be
/// given exactly on the frames restore() will cover the whole view.
void test_advise_suppresses_the_clear_only_when_restore_covers_the_view(void) {
    Harness h;
    ScrollingLayerSnapshot snapshot;
    const int camX = 30;
    const int camY = 50;
    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, kRecenterMargin, kRecenterMargin));
    const ScrollingLayerDrawContext ctx{nullptr, &drawWorldPattern};

    // 1. No capture: nothing covers the frame, so the clear must still happen.
    std::memset(gFrameBuffer, kSentinel, sizeof(gFrameBuffer));
    snapshot.adviseFramebufferBeforeBeginFrame(*h.renderer, camX, camY);
    h.renderer->beginFrame();
    static uint8_t probe[kFbBytes];
    std::memset(probe, kSurvivor, sizeof(probe));
    TEST_ASSERT_FALSE_MESSAGE(h.renderer->restoreDirtyCellsFromSnapshot(probe),
                              "without a capture the advice must not suppress the clear");

    // 2. Captured, and the camera is inside the margin: restore covers the whole
    //    view, so the frame must survive beginFrame() untouched.
    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, camX, camY, ctx));
    std::memset(gFrameBuffer, kSentinel, sizeof(gFrameBuffer));
    snapshot.adviseFramebufferBeforeBeginFrame(*h.renderer, camX + kRecenterMargin, camY);
    h.renderer->beginFrame();
    for (std::size_t i = 0; i < kFbBytes; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(
            kSentinel, gFrameBuffer[i],
            "a frame restore will cover must keep the framebuffer it is about to restore over");
    }

    // 3. A delta that needs a recentre: restore cannot cover it, so no advice and
    //    the cells the capture marked are cleared as usual.
    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, camX, camY, ctx));
    std::memset(gFrameBuffer, kSentinel, sizeof(gFrameBuffer));
    snapshot.adviseFramebufferBeforeBeginFrame(*h.renderer, camX + kRecenterMargin + 1, camY);
    h.renderer->beginFrame();
    for (std::size_t i = 0; i < kFbBytes; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(
            0, gFrameBuffer[i],
            "a frame restore cannot cover must not have its clear suppressed");
    }
}

/// One axis with margin 0: no horizontal buffer exists, so any horizontal delta
/// (even one inside 2*margin) must be refused, while the vertical axis still
/// recentres (C2/S5).
void test_probe_zero_margin_axis_refuses_and_vertical_still_recentres(void) {
    Harness h;
    Oracle oracle;
    ScrollingLayerSnapshot snapshot;
    const int camX = 40;
    const int camY = -12;

    TEST_ASSERT_TRUE(snapshot.allocateForLogicalSize(kFbWidth, kFbHeight, 0, kRecenterMargin));
    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, camX, camY,
                                      ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));

    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, camX + 1, camY,
                                        ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    TEST_ASSERT_FALSE(snapshot.canRestore(camX + 1, camY));

    TEST_ASSERT_TRUE(snapshot.recenter(*h.renderer, camX, camY + kRecenterMargin + 1,
                                       ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    drawReference(oracle, camX, camY + kRecenterMargin + 1);
    assertFrameEquals(oracle.framebuffer, "vertical recentre on a margin-0-X snapshot");

    TEST_ASSERT_TRUE(snapshot.restore(*h.renderer, camX, camY + kRecenterMargin + 1 - kRecenterMargin));
    drawReference(oracle, camX, camY + 1);
    assertFrameEquals(oracle.framebuffer, "restore at the far edge of the new margin");

    TEST_ASSERT_FALSE(snapshot.restore(*h.renderer, camX + 1, camY + kRecenterMargin + 1));
}

/// Refusals must not touch the stored buffer, the framebuffer or the offset,
/// and the full |dx| strip must be filled: hashing the whole buffer through the
/// four margin-corner restores proves both (S5/S6).
void test_probe_refusals_leave_the_buffer_byte_identical(void) {
    Harness h;
    ScrollingLayerSnapshot snapshot;
    const int camX = 100;
    const int camY = 60;

    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, kRecenterMargin, kRecenterMargin));
    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, camX, camY,
                                      ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));

    const uint64_t before = bufferFingerprint(snapshot, *h.renderer, camX, camY);
    TEST_ASSERT_TRUE(before != 0u);

    h.renderer->setDisplayOffset(-7, 9);
    std::memset(gFrameBuffer, kSurvivor, sizeof(gFrameBuffer));

    // Inside the margin: restore() is the path.
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, camX, camY,
                                        ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, camX + kRecenterMargin,
                                        camY - kRecenterMargin,
                                        ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    // Beyond 2*margin: capture() is the path.
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, camX + 2 * kRecenterMargin + 1, camY,
                                        ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, camX,
                                        camY - (2 * kRecenterMargin + 1),
                                        ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    // No callback.
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, camX + kRecenterMargin + 1, camY,
                                        ScrollingLayerDrawContext{nullptr, nullptr}));

    for (std::size_t i = 0; i < kFbBytes; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(kSurvivor, gFrameBuffer[i],
                                        "a refused recentre must not write the framebuffer");
    }
    TEST_ASSERT_EQUAL_INT(-7, h.renderer->getXOffset());
    TEST_ASSERT_EQUAL_INT(9, h.renderer->getYOffset());
    TEST_ASSERT_TRUE(snapshot.canRestore(camX, camY));

    TEST_ASSERT_EQUAL_UINT64(before, bufferFingerprint(snapshot, *h.renderer, camX, camY));
}

/// Two recentres back to back: the anchor and the newly filled margin must stay
/// consistent in both directions (S5).
void test_probe_two_recentres_in_sequence_stay_valid(void) {
    Harness h;
    Oracle oracle;
    ScrollingLayerSnapshot snapshot;
    const int camX = 100;
    const int camY = 200;
    const ScrollingLayerDrawContext ctx{nullptr, &drawWorldPattern};

    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, kRecenterMargin, kRecenterMargin));
    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, camX, camY, ctx));

    TEST_ASSERT_TRUE(snapshot.recenter(*h.renderer, camX + 17, camY, ctx));
    drawReference(oracle, camX + 17, camY);
    assertFrameEquals(oracle.framebuffer, "first recentre");

    TEST_ASSERT_TRUE(snapshot.recenter(*h.renderer, camX + 34, camY, ctx));
    drawReference(oracle, camX + 34, camY);
    assertFrameEquals(oracle.framebuffer, "second recentre, same direction");

    TEST_ASSERT_TRUE(snapshot.restore(*h.renderer, camX + 34 - kRecenterMargin, camY));
    drawReference(oracle, camX + 34 - kRecenterMargin, camY);
    assertFrameEquals(oracle.framebuffer, "restore at the trailing edge after two recentres");

    // Back in two legal steps: 34 -> 17 -> 0, each a delta of 17.
    TEST_ASSERT_TRUE(snapshot.recenter(*h.renderer, camX + 17, camY, ctx));
    drawReference(oracle, camX + 17, camY);
    assertFrameEquals(oracle.framebuffer, "recentre back, step one");
    TEST_ASSERT_TRUE(snapshot.recenter(*h.renderer, camX, camY, ctx));
    drawReference(oracle, camX, camY);
    assertFrameEquals(oracle.framebuffer, "recentre back to the original camera");
}

/// The advice's usable() guard: after a logical resize the capture can no
/// longer restore, so the clear must not be suppressed (S6/advise guard).
void test_probe_advise_skips_a_resized_renderer(void) {
    Harness h;
    ScrollingLayerSnapshot snapshot;
    const int camX = 10;
    const int camY = 20;
    const int smallH = kFbHeight / 2;

    TEST_ASSERT_TRUE(snapshot.allocateForRenderer(*h.renderer, kRecenterMargin, kRecenterMargin));
    TEST_ASSERT_TRUE(snapshot.capture(*h.renderer, camX, camY,
                                      ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));

    h.renderer->setDisplaySize(kFbWidth, smallH);
    // Consume the full-dirty state the resize installed; the mock's clearBuffer
    // does not touch the sprite buffer, so the observable path is the selective
    // cell clear, which needs marks from the previous frame.
    h.renderer->beginFrame();
    TEST_ASSERT_FALSE(snapshot.restore(*h.renderer, camX, camY));
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, camX + kRecenterMargin + 1, camY,
                                        ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    TEST_ASSERT_FALSE(snapshot.capture(*h.renderer, camX, camY,
                                       ScrollingLayerDrawContext{nullptr, &drawWorldPattern}));
    h.renderer->markScrollingSnapshotRect(0, 0, kFbWidth, smallH);

    std::memset(gFrameBuffer, kSentinel, sizeof(gFrameBuffer));
    TEST_ASSERT_TRUE(snapshot.canRestore(camX, camY));
    snapshot.adviseFramebufferBeforeBeginFrame(*h.renderer, camX, camY);
    h.renderer->beginFrame();

    for (std::size_t i = 0; i < static_cast<std::size_t>(kFbWidth * smallH); ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(
            0, gFrameBuffer[i],
            "the advice must not suppress the clear for a renderer restore() refuses");
    }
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
    TEST_ASSERT_FALSE(snapshot.recenter(*h.renderer, 0, 0, ScrollingLayerDrawContext{}));
    TEST_ASSERT_FALSE(snapshot.canRestore(0, 0));
    snapshot.adviseFramebufferBeforeBeginFrame(*h.renderer, 0, 0);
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
    RUN_TEST(test_no_capture_means_no_restore_no_recenter_no_advice);
    RUN_TEST(test_capture_leaves_the_reference_view_and_the_offset);
    RUN_TEST(test_restore_delta_zero_matches_reference);
    RUN_TEST(test_restore_deltas_within_margin_match_reference);
    RUN_TEST(test_restore_refuses_a_delta_beyond_the_margin);
    RUN_TEST(test_restore_marks_the_whole_view_in_the_dirty_grid);
    RUN_TEST(test_capture_requires_a_callback_and_an_8bpp_framebuffer);
    RUN_TEST(test_capture_without_allocation_reports_false);
    RUN_TEST(test_recenter_single_axis_deltas_match_reference);
    RUN_TEST(test_recenter_diagonal_deltas_match_reference);
    RUN_TEST(test_recenter_fills_the_whole_exposed_strip);
    RUN_TEST(test_recenter_refuses_outside_its_domain);
    RUN_TEST(test_recenter_marks_the_whole_view_in_the_dirty_grid);
    RUN_TEST(test_advise_suppresses_the_clear_only_when_restore_covers_the_view);
    RUN_TEST(test_probe_zero_margin_axis_refuses_and_vertical_still_recentres);
    RUN_TEST(test_probe_refusals_leave_the_buffer_byte_identical);
    RUN_TEST(test_probe_two_recentres_in_sequence_stay_valid);
    RUN_TEST(test_probe_advise_skips_a_resized_renderer);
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
