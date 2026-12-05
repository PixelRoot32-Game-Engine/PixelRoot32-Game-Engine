/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */

#include <unity.h>
#include <cstring>

#include "graphics/DirtyGrid.h"
#include "graphics/PresentBands.h"
#include "../../test_config.h"

using namespace pixelroot32::graphics;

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
    return UNITY_END();
}
