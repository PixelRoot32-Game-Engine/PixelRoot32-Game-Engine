/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */

#include <unity.h>
#include <algorithm>
#include <cstring>
#include <vector>

#include "graphics/DirtyGrid.h"
#include "graphics/PresentBands.h"
#include "../../test_config.h"

using namespace pixelroot32::graphics;

namespace {

// A 64x64 surface: eight cell rows, enough for the mover to leave rows behind
// it without ever covering enough to trip the full-frame fallback.
constexpr int kSurfaceW = 64;
constexpr int kSurfaceH = 64;
constexpr int kMoverW = 8;
constexpr int kMoverH = 8;
constexpr uint8_t kBackground = 0x24;
constexpr uint8_t kMover = 0xE0;

void fillRect8(std::vector<uint8_t>& fb, int x, int y, int w, int h, uint8_t value) {
    for (int row = y; row < y + h; ++row) {
        if (row < 0 || row >= kSurfaceH) {
            continue;
        }
        for (int col = x; col < x + w; ++col) {
            if (col < 0 || col >= kSurfaceW) {
                continue;
            }
            fb[static_cast<size_t>(row) * kSurfaceW + col] = value;
        }
    }
}

int countDifferingPixels(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    int differing = 0;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i) {
        if (a[i] != b[i]) {
            ++differing;
        }
    }
    return differing;
}

/**
 * One scene running against one display, at the pixel level.
 *
 * `fb` is what the scene drew (the driver's 8bpp surface) and `panel` is what
 * the present actually pushed to the glass. Nothing else copies between them,
 * so a row the present skipped keeps the previous frame's pixels on the panel —
 * which is exactly what a trail looks like in the buffer, before any human has
 * to squint at the screen.
 */
struct PresentHarness {
    DirtyGrid grid;
    std::vector<uint8_t> fb;
    std::vector<uint8_t> panel;
    int presentedRows = 0;  ///< Rows pushed to the panel, all frames.
    int bandedFrames = 0;   ///< Frames the builder answered with bands, not a fallback.

    bool init() {
        fb.assign(static_cast<size_t>(kSurfaceW) * kSurfaceH, kBackground);
        panel.assign(fb.size(), kBackground);
        return grid.init(kSurfaceW, kSurfaceH);
    }

    /// Renderer::beginFrame: last frame's cells go back to the background.
    void beginFrame() {
        grid.swapAndClear();
        grid.clearFramebuffer8FromPrev(fb.data(), kSurfaceW, kSurfaceH, kBackground);
    }

    void drawMover(int x, int y) {
        fillRect8(fb, x, y, kMoverW, kMoverH, kMover);
        grid.markRect(x, y, kMoverW, kMoverH);
    }

    /// The reference present: every row of the frame reaches the panel.
    void presentFull() {
        panel = fb;
        presentedRows += kSurfaceH;
    }

    /// The banded present: push exactly the rows `source` names, or everything
    /// when the builder asks for the full-frame fallback. Taking the grid as a
    /// parameter lets a test present a deliberately wrong set of rows.
    void presentBanded(const DirtyGrid& source) {
        PresentBands bands;
        if (!buildPresentBands(source, kSurfaceH, bands)) {
            presentFull();
            return;
        }
        for (int i = 0; i < bands.count; ++i) {
            const size_t begin = static_cast<size_t>(bands.spans[i].y0) * kSurfaceW;
            const size_t end = static_cast<size_t>(bands.spans[i].y1) * kSurfaceW;
            std::copy(fb.begin() + static_cast<std::ptrdiff_t>(begin),
                      fb.begin() + static_cast<std::ptrdiff_t>(end),
                      panel.begin() + static_cast<std::ptrdiff_t>(begin));
        }
        presentedRows += bands.rows;
        ++bandedFrames;
    }
};

}  // namespace

void setUp(void) {
    test_setup();
}

void tearDown(void) {
    test_teardown();
}

void test_present_bands_empty_grid_falls_back(void) {
    DirtyGrid g;
    (void)g.init(64, 64);
    PresentBands b;
    TEST_ASSERT_FALSE(buildPresentBands(g, 64, b));
    TEST_ASSERT_EQUAL_INT(0, b.count);
}

void test_present_bands_full_dirty_falls_back(void) {
    DirtyGrid g;
    (void)g.init(64, 64);
    g.markAll();
    g.setFullDirty(true);
    PresentBands b;
    TEST_ASSERT_FALSE(buildPresentBands(g, 64, b));
}

void test_present_bands_single_row_is_one_band(void) {
    DirtyGrid g;
    (void)g.init(64, 64);
    g.markCell(0, 2);  // cell row 2 -> pixels [16, 24)
    PresentBands b;
    TEST_ASSERT_TRUE(buildPresentBands(g, 64, b));
    TEST_ASSERT_EQUAL_INT(1, b.count);
    TEST_ASSERT_EQUAL_UINT16(16, b.spans[0].y0);
    TEST_ASSERT_EQUAL_UINT16(24, b.spans[0].y1);
    TEST_ASSERT_EQUAL_INT(8, b.rows);
}

void test_present_bands_adjacent_rows_merge(void) {
    DirtyGrid g;
    (void)g.init(64, 64);
    g.markCell(3, 1);
    g.markCell(5, 2);
    g.markCell(1, 3);
    PresentBands b;
    TEST_ASSERT_TRUE(buildPresentBands(g, 64, b));
    TEST_ASSERT_EQUAL_INT(1, b.count);
    TEST_ASSERT_EQUAL_UINT16(8, b.spans[0].y0);
    TEST_ASSERT_EQUAL_UINT16(32, b.spans[0].y1);
}

void test_present_bands_previous_frame_marks_count(void) {
    DirtyGrid g;
    (void)g.init(64, 64);
    g.markCell(0, 5);
    g.swapAndClear();  // the mark becomes prev, curr is empty
    TEST_ASSERT_EQUAL_UINT32(0u, g.countCurrMarkedCells());
    PresentBands b;
    TEST_ASSERT_TRUE(buildPresentBands(g, 64, b));
    TEST_ASSERT_EQUAL_INT(1, b.count);
    TEST_ASSERT_EQUAL_UINT16(40, b.spans[0].y0);
    TEST_ASSERT_EQUAL_UINT16(48, b.spans[0].y1);
}

void test_present_bands_keeps_gap_between_distant_rows(void) {
    DirtyGrid g;
    (void)g.init(64, 64);
    g.markCell(0, 0);
    g.markCell(0, 4);
    PresentBands b;
    TEST_ASSERT_TRUE(buildPresentBands(g, 64, b));
    TEST_ASSERT_EQUAL_INT(2, b.count);
    TEST_ASSERT_EQUAL_UINT16(0, b.spans[0].y0);
    TEST_ASSERT_EQUAL_UINT16(8, b.spans[0].y1);
    TEST_ASSERT_EQUAL_UINT16(32, b.spans[1].y0);
    TEST_ASSERT_EQUAL_UINT16(40, b.spans[1].y1);
    TEST_ASSERT_EQUAL_INT(16, b.rows);
}

void test_present_bands_collapses_to_max_bands(void) {
    DirtyGrid g;
    (void)g.init(512, 512);  // 64 cell rows: one touched row every other one
    for (int cy = 0; cy < 64; cy += 2) {
        g.markCell(0, static_cast<uint8_t>(cy));
    }
    PresentBands b;
    TEST_ASSERT_TRUE(buildPresentBands(g, 512, b));
    TEST_ASSERT_TRUE(b.count <= PresentBands::kMaxBands);
    TEST_ASSERT_TRUE(b.count > 0);
    // Merging spans the gaps, so the covered row count grows with each merge,
    // but never past the frame.
    TEST_ASSERT_TRUE(b.spans[b.count - 1].y1 <= 512);
    for (int i = 1; i < b.count; ++i) {
        TEST_ASSERT_TRUE(b.spans[i].y0 > b.spans[i - 1].y0);
        TEST_ASSERT_TRUE(b.spans[i].y0 >= b.spans[i - 1].y1);
    }
}

void test_present_bands_high_coverage_falls_back(void) {
    DirtyGrid g;
    (void)g.init(64, 64);
    for (int cx = 0; cx < 8; ++cx) {
        for (int cy = 0; cy < 7; ++cy) {  // 7 of 8 cell rows
            g.markCell(static_cast<uint8_t>(cx), static_cast<uint8_t>(cy));
        }
    }
    PresentBands b;
    TEST_ASSERT_FALSE(buildPresentBands(g, 64, b));
}

void test_present_bands_clamps_last_band_to_height(void) {
    DirtyGrid g;
    (void)g.init(64, 64);
    g.markCell(0, 7);  // last cell row is pixels [56, 64)
    PresentBands b;
    // The grid can describe rows the frame does not have (a 60 px canvas still
    // has 8 cell rows), so the band is clamped to the height being presented.
    TEST_ASSERT_TRUE(buildPresentBands(g, 60, b));
    TEST_ASSERT_EQUAL_INT(1, b.count);
    TEST_ASSERT_EQUAL_UINT16(56, b.spans[0].y0);
    TEST_ASSERT_EQUAL_UINT16(60, b.spans[0].y1);
    TEST_ASSERT_EQUAL_INT(4, b.rows);
}

void test_present_bands_matches_full_present_pixel_for_pixel(void) {
    PresentHarness full;
    PresentHarness banded;
    TEST_ASSERT_TRUE(full.init());
    TEST_ASSERT_TRUE(banded.init());

    constexpr int kSteps = 24;
    for (int step = 0; step < kSteps; ++step) {
        // Down and across: every frame relinquishes rows the next one does not
        // cover, which is where a trail would appear.
        const int x = kMoverW * (step % 5);
        const int y = (3 * step) % (kSurfaceH - kMoverH);

        full.beginFrame();
        full.drawMover(x, y);
        full.presentFull();

        banded.beginFrame();
        banded.drawMover(x, y);
        banded.presentBanded(banded.grid);

        TEST_ASSERT_EQUAL_INT_MESSAGE(0, countDifferingPixels(full.panel, banded.panel),
                                      "banded present diverged from the full present");
    }

    // Falling back on every frame would compare full against full, so require
    // that the bands were used and that they actually saved rows.
    TEST_ASSERT_EQUAL_INT(kSteps, banded.bandedFrames);
    TEST_ASSERT_TRUE(banded.presentedRows < full.presentedRows);
}

void test_present_bands_curr_only_leaves_a_trail(void) {
    // The same pixel comparison, aimed at the bug the builder's `prev` half
    // exists to prevent: presenting only the cells this frame marked. The rows
    // the mover has left keep the sprite on the panel, so the panels must
    // differ -- otherwise this test could not catch a trail.
    PresentHarness correct;
    PresentHarness currOnly;
    TEST_ASSERT_TRUE(correct.init());
    TEST_ASSERT_TRUE(currOnly.init());

    int differingFrames = 0;
    constexpr int kSteps = 8;
    for (int step = 0; step < kSteps; ++step) {
        const int x = kMoverW * (step % 4);
        const int y = 4 * step;

        correct.beginFrame();
        correct.drawMover(x, y);
        correct.presentBanded(correct.grid);

        currOnly.beginFrame();
        currOnly.drawMover(x, y);
        DirtyGrid thisFrameOnly;
        TEST_ASSERT_TRUE(thisFrameOnly.init(kSurfaceW, kSurfaceH));
        thisFrameOnly.markRect(x, y, kMoverW, kMoverH);
        currOnly.presentBanded(thisFrameOnly);

        if (countDifferingPixels(correct.panel, currOnly.panel) != 0) {
            ++differingFrames;
        }
    }

    TEST_ASSERT_TRUE_MESSAGE(differingFrames > 0,
                             "a curr-only present must leave a trail the test can see");
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_present_bands_empty_grid_falls_back);
    RUN_TEST(test_present_bands_full_dirty_falls_back);
    RUN_TEST(test_present_bands_single_row_is_one_band);
    RUN_TEST(test_present_bands_adjacent_rows_merge);
    RUN_TEST(test_present_bands_previous_frame_marks_count);
    RUN_TEST(test_present_bands_keeps_gap_between_distant_rows);
    RUN_TEST(test_present_bands_collapses_to_max_bands);
    RUN_TEST(test_present_bands_high_coverage_falls_back);
    RUN_TEST(test_present_bands_clamps_last_band_to_height);
    RUN_TEST(test_present_bands_matches_full_present_pixel_for_pixel);
    RUN_TEST(test_present_bands_curr_only_leaves_a_trail);
    return UNITY_END();
}
