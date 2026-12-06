/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */

#include <unity.h>
#include <cstring>
#include "graphics/DirtyGrid.h"
#include "../../test_config.h"

using namespace pixelroot32::graphics;

void setUp(void) {
    test_setup();
}

void tearDown(void) {
    test_teardown();
}

void test_dirty_grid_init_grid_size_128(void) {
    DirtyGrid g;
    (void)g.init(128, 128);
    TEST_ASSERT_EQUAL_UINT8(16, g.getCols());
    TEST_ASSERT_EQUAL_UINT8(16, g.getRows());
    TEST_ASSERT_FALSE(g.isFullDirty());
}

void test_dirty_grid_init_grid_size_240(void) {
    DirtyGrid g;
    (void)g.init(240, 240);
    TEST_ASSERT_EQUAL_UINT8(30, g.getCols());
    TEST_ASSERT_EQUAL_UINT8(30, g.getRows());
}

void test_dirty_grid_mark_cell_swap_prev(void) {
    DirtyGrid g;
    (void)g.init(64, 64);
    g.markCell(3, 2);
    TEST_ASSERT_FALSE(g.isPrevDirty(3, 2));
    g.swapAndClear();
    TEST_ASSERT_TRUE(g.isPrevDirty(3, 2));
}

void test_dirty_grid_mark_rect_covers_cells(void) {
    DirtyGrid g;
    (void)g.init(32, 32);
    g.markRect(0, 0, 17, 8);
    TEST_ASSERT_FALSE(g.isPrevDirty(0, 0));
    TEST_ASSERT_FALSE(g.isPrevDirty(2, 0));
    g.swapAndClear();
    TEST_ASSERT_TRUE(g.isPrevDirty(0, 0));
    TEST_ASSERT_TRUE(g.isPrevDirty(1, 0));
    TEST_ASSERT_TRUE(g.isPrevDirty(2, 0));
    TEST_ASSERT_FALSE(g.isPrevDirty(0, 1));
}

void test_dirty_grid_mark_rect_clipped(void) {
    DirtyGrid g;
    (void)g.init(16, 16);
    g.markRect(-50, -50, 100, 100);
    g.swapAndClear();
    TEST_ASSERT_TRUE(g.isPrevDirty(0, 0));
    TEST_ASSERT_TRUE(g.isPrevDirty(1, 1));
}

void test_dirty_grid_swap_clears_curr_next_frame_pattern(void) {
    DirtyGrid g;
    (void)g.init(24, 24);
    g.markCell(0, 0);
    g.swapAndClear();
    TEST_ASSERT_TRUE(g.isPrevDirty(0, 0));
    g.markCell(1, 1);
    TEST_ASSERT_FALSE(g.isPrevDirty(1, 1));
    g.swapAndClear();
    TEST_ASSERT_FALSE(g.isPrevDirty(0, 0));
    TEST_ASSERT_TRUE(g.isPrevDirty(1, 1));
}

void test_dirty_grid_mark_all(void) {
    DirtyGrid g;
    (void)g.init(8, 8);
    TEST_ASSERT_FALSE(g.isFullDirty());
    g.markAll();
    TEST_ASSERT_TRUE(g.isFullDirty());
}

void test_dirty_grid_out_of_bounds_mark_ignored(void) {
    DirtyGrid g;
    (void)g.init(16, 16);
    g.markCell(255, 255);
    g.swapAndClear();
    TEST_ASSERT_FALSE(g.isPrevDirty(255, 255));
}

void test_dirty_grid_mark_rect_invalid_size(void) {
    DirtyGrid g;
    (void)g.init(16, 16);
    g.markRect(0, 0, 0, 8);
    g.markRect(0, 0, 8, 0);
    g.swapAndClear();
    TEST_ASSERT_FALSE(g.isPrevDirty(0, 0));
}

void test_dirty_grid_popcount_prev_curr(void) {
    DirtyGrid g;
    (void)g.init(16, 16);
    g.markCell(1, 0);
    TEST_ASSERT_EQUAL_UINT32(1u, g.countCurrMarkedCells());
    TEST_ASSERT_EQUAL_UINT32(0u, g.countPrevMarkedCells());
    g.swapAndClear();
    TEST_ASSERT_EQUAL_UINT32(1u, g.countPrevMarkedCells());
    TEST_ASSERT_EQUAL_UINT32(0u, g.countCurrMarkedCells());
}

void test_dirty_grid_clear_framebuffer8_from_prev_one_cell(void) {
    DirtyGrid g;
    (void)g.init(16, 16);
    uint8_t buf[256];
    std::memset(buf, 0x7Fu, sizeof(buf));
    g.markRect(0, 0, 8, 8);
    g.swapAndClear();
    g.clearFramebuffer8FromPrev(buf, 16, 16, 0);
    TEST_ASSERT_EQUAL_UINT8(0, buf[0]);
    TEST_ASSERT_EQUAL_UINT8(0, buf[7]);
    TEST_ASSERT_EQUAL_UINT8(0, buf[16 + 7]);
    TEST_ASSERT_EQUAL_UINT8(0x7Fu, buf[16 * 15 + 15]);
}

void test_dirty_grid_clear_framebuffer8_row_run_merges_adjacent_cells(void) {
    DirtyGrid g;
    constexpr int kW = 24;
    constexpr int kH = 16;
    (void)g.init(kW, kH);
    uint8_t buf[kW * kH];
    std::memset(buf, 0xCDu, sizeof(buf));
    g.markCell(0, 0);
    g.markCell(1, 0);
    g.swapAndClear();
    g.clearFramebuffer8FromPrev(buf, kW, kH, 0);
    for (int x = 0; x < 16; ++x) {
        TEST_ASSERT_EQUAL_UINT8(0, buf[x]);
    }
    for (int x = 16; x < kW; ++x) {
        TEST_ASSERT_EQUAL_UINT8(0xCDu, buf[x]);
    }
    TEST_ASSERT_EQUAL_UINT8(0xCDu, buf[8 * kW]);
}

// =============================================================================
// Phase 4: DirtyGrid partial byte path tests (DG-01 through DG-06)
// =============================================================================

// DG-01: Partial byte in middle of row — bits != 0xFF && bits != 0 path
void test_dirty_grid_clear_partial_byte_mid_row(void) {
    DirtyGrid g;
    (void)g.init(32, 8);   // 4 cols × 1 row
    uint8_t buf[32 * 8];   // 32px × 8px
    std::memset(buf, 0xFFu, sizeof(buf));

    // Mark cell 3 only (bit 3 in byte 0) — partial byte (0x08, not 0xFF)
    g.markCell(3, 0);
    g.swapAndClear();

    g.clearFramebuffer8FromPrev(buf, 32, 8, 0);

    // Cell 3 covers pixels (24,0) to (31,7)
    for (int y = 0; y < 8; ++y) {
        for (int x = 24; x < 32; ++x) {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, buf[y * 32 + x],
                "Cell 3 pixels should be cleared");
        }
        for (int x = 0; x < 24; ++x) {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xFFu, buf[y * 32 + x],
                "Cells 0-2 pixels should be untouched");
        }
    }
}

// DG-02: All-0xFF run spanning multiple bytes in same row
void test_dirty_grid_clear_run_spanning_two_bytes(void) {
    DirtyGrid g;
    constexpr int kW = 128;
    constexpr int kH = 8;
    (void)g.init(kW, kH);  // 16 cols × 1 row → 2 bytes per row
    uint8_t buf[kW * kH];
    std::memset(buf, 0xFFu, sizeof(buf));

    // Mark cells 0-15 (all 16 cols) → both bytes = 0xFF
    g.markRect(0, 0, kW, 8);
    g.swapAndClear();

    g.clearFramebuffer8FromPrev(buf, kW, kH, 0);

    // All 128×8 pixels should be cleared (merged memset run)
    for (int i = 0; i < kW * kH; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, buf[i],
            "All pixels should be cleared for 0xFF run spanning 2 bytes");
    }
}

void test_dirty_grid_clear_run_spanning_three_cells(void) {
    DirtyGrid g;
    constexpr int kW = 24;
    constexpr int kH = 8;
    (void)g.init(kW, kH);  // 3 cols → 1 byte
    uint8_t buf[kW * kH];
    std::memset(buf, 0xFFu, sizeof(buf));

    // Mark cells 0,1,2 (3 consecutive cells in 1 byte)
    g.markCell(0, 0);
    g.markCell(1, 0);
    g.markCell(2, 0);
    g.swapAndClear();

    g.clearFramebuffer8FromPrev(buf, kW, kH, 0);

    // Pixels 0-23 should be 0, rest of buffer untouched (no more rows)
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, buf[y * kW + x],
                "All pixels in first cell row should be cleared");
        }
    }
}

// DG-03: Partial byte at row end — bits != 0xFF path with partial row width
void test_dirty_grid_clear_partial_byte_row_end(void) {
    DirtyGrid g;
    constexpr int kW = 30;
    constexpr int kH = 8;
    (void)g.init(kW, kH);  // 4 cols → 1 byte (ceil(30/8) = 4)
    uint8_t buf[kW * kH];
    std::memset(buf, 0xFFu, sizeof(buf));

    // Mark last 2 cells (1 and 2; col 0 unmarked)
    g.markCell(1, 0);
    g.markCell(2, 0);
    g.swapAndClear();

    g.clearFramebuffer8FromPrev(buf, kW, kH, 0);

    // Cell 1 = pixels (8-15), Cell 2 = pixels (16-23)
    for (int y = 0; y < kH; ++y) {
        for (int x = 8; x < 24; ++x) {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, buf[y * kW + x],
                "Cells 1-2 pixels should be cleared");
        }
        // Cell 0 pixels unchanged
        for (int x = 0; x < 8; ++x) {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xFFu, buf[y * kW + x],
                "Cell 0 pixels should be untouched");
        }
    }
}

// DG-04: Skip zero-byte segments — gap of unmarked cells between marked cells
void test_dirty_grid_clear_skips_zero_bytes(void) {
    DirtyGrid g;
    constexpr int kW = 192;
    constexpr int kH = 8;
    (void)g.init(kW, kH);  // 24 cols → 3 bytes per row
    uint8_t buf[kW * kH];
    std::memset(buf, 0xFFu, sizeof(buf));

    // Mark cell 0 (byte 0) and cell 16 (byte 2) → byte 1 = 0x00
    g.markCell(0, 0);
    g.markCell(16, 0);
    g.swapAndClear();

    g.clearFramebuffer8FromPrev(buf, kW, kH, 0);

    // Cell 0 pixels (0-7) cleared
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < 8; ++x) {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, buf[y * kW + x],
                "Cell 0 pixels should be cleared");
        }
    }
    // Cell 16 pixels (128-135) cleared
    for (int y = 0; y < kH; ++y) {
        for (int x = 128; x < 136; ++x) {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, buf[y * kW + x],
                "Cell 16 pixels should be cleared");
        }
    }
    // Middle bytes (cells 8-15, pixels 64-127) should still be 0xFF
    for (int y = 0; y < kH; ++y) {
        for (int x = 64; x < 128; ++x) {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xFFu, buf[y * kW + x],
                "Middle byte region should be untouched");
        }
    }
}

// DG-05: Clear is clamped to framebuffer width
void test_dirty_grid_clear_clamped_to_framebuffer(void) {
    DirtyGrid g;
    constexpr int kGridW = 64;
    constexpr int kFbW = 20;
    constexpr int kH = 8;
    (void)g.init(kGridW, kH);  // 8 cols × 1 row
    uint8_t buf[kFbW * kH];
    std::memset(buf, 0xFFu, sizeof(buf));

    // Mark cell 3 (pixels 24-31) — beyond framebuffer width 20
    g.markCell(3, 0);
    g.swapAndClear();

    // Should not crash — cell 3 start px=24 ≥ framebufferWidth=20, so skipped
    g.clearFramebuffer8FromPrev(buf, kFbW, kH, 0);

    // All pixels should remain 0xFF since cell 3 is clamped out
    for (int i = 0; i < kFbW * kH; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xFFu, buf[i],
            "No pixels should change when marked cell is beyond framebuffer");
    }
}

// DG-06: prev=nullptr → early return (default constructed grid)
void test_dirty_grid_clear_prev_nullptr(void) {
    DirtyGrid g;  // not initialized → prev = nullptr
    uint8_t buf[64];
    std::memset(buf, 0xFFu, sizeof(buf));

    // Should return early without crashing
    g.clearFramebuffer8FromPrev(buf, 16, 16, 0);

    // Buffer untouched
    for (int i = 0; i < 64; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xFFu, buf[i],
            "Buffer should be untouched when prev=nullptr");
    }
}

// =============================================================================
// Partial edge cell: a logical surface that is not a multiple of the 8px cell
// must still be fully covered. The sweep clips the partial cell against the
// framebuffer, so the grid must include it; otherwise the right/bottom strip is
// never cleared or restored.
// =============================================================================

// ceil(100/8) = 13, not the floored 12.
void test_dirty_grid_init_partial_edge_rounds_up(void) {
    DirtyGrid g;
    (void)g.init(100, 100);
    TEST_ASSERT_EQUAL_UINT8(13, g.getCols());
    TEST_ASSERT_EQUAL_UINT8(13, g.getRows());
}

// A draw at the last pixel must mark the partial edge cell.
void test_dirty_grid_mark_rect_marks_partial_edge_cell(void) {
    DirtyGrid g;
    (void)g.init(100, 100);
    g.markRect(99, 99, 1, 1);
    g.swapAndClear();
    TEST_ASSERT_TRUE(g.isPrevDirty(12, 12));
}

// The selective clear must blank the partial 4x4 corner (pixels 96..99) and
// leave the last fully-covered cell's corner (95,95) untouched.
void test_dirty_grid_clear_covers_partial_corner(void) {
    DirtyGrid g;
    constexpr int kW = 100;
    constexpr int kH = 100;
    (void)g.init(kW, kH);
    uint8_t buf[kW * kH];
    std::memset(buf, 0xFFu, sizeof(buf));

    g.markRect(99, 99, 1, 1);
    g.swapAndClear();
    g.clearFramebuffer8FromPrev(buf, kW, kH, 0);

    for (int y = 96; y < 100; ++y) {
        for (int x = 96; x < 100; ++x) {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, buf[y * kW + x],
                "Partial corner pixels should be cleared");
        }
    }
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xFFu, buf[95 * kW + 95],
        "Unmarked pixel above the partial cell should be untouched");
}

// The restore must copy the partial 4x4 corner from the snapshot and leave
// (95,95) alone.
void test_dirty_grid_restore_covers_partial_corner(void) {
    DirtyGrid g;
    constexpr int kW = 100;
    constexpr int kH = 100;
    (void)g.init(kW, kH);
    uint8_t fb[kW * kH];
    uint8_t snap[kW * kH];
    std::memset(fb, 0xFFu, sizeof(fb));
    std::memset(snap, 0x11u, sizeof(snap));

    g.markRect(99, 99, 1, 1);
    g.swapAndClear();
    g.restoreFramebuffer8FromPrev(fb, snap, kW, kH);

    for (int y = 96; y < 100; ++y) {
        for (int x = 96; x < 100; ++x) {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(0x11u, fb[y * kW + x],
                "Partial corner pixels should come from the snapshot");
        }
    }
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xFFu, fb[95 * kW + 95],
        "Unmarked pixel above the partial cell should be untouched");
}

// The cell-count limit is applied to the ceiled count: a width that floors to
// 255 but ceils to 256 must be rejected rather than silently under-covered.
void test_dirty_grid_init_cell_limit_is_ceiled(void) {
    DirtyGrid g;
    TEST_ASSERT_TRUE(g.init(2040, 8));
    TEST_ASSERT_EQUAL_UINT8(255, g.getCols());
    TEST_ASSERT_EQUAL_UINT8(1, g.getRows());

    TEST_ASSERT_FALSE(g.init(2041, 8));
    TEST_ASSERT_EQUAL_UINT8(0, g.getCols());
    TEST_ASSERT_EQUAL_UINT8(0, g.getRows());
}

// markAll() drives the full 13x13 grid; the sweep must never write past the
// 100x100 framebuffer into the canary bytes on either side.
void test_dirty_grid_partial_edge_clear_writes_in_bounds(void) {
    DirtyGrid g;
    constexpr int kW = 100;
    constexpr int kH = 100;
    (void)g.init(kW, kH);

    static uint8_t buf[kW * kH + 2];
    std::memset(buf, 0xFFu, sizeof(buf));
    buf[0] = 0xAAu;
    buf[kW * kH + 1] = 0xBBu;
    uint8_t* fb = buf + 1;

    g.markAll();
    g.swapAndClear();
    g.clearFramebuffer8FromPrev(fb, kW, kH, 0);

    for (int i = 0; i < kW * kH; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(0, fb[i],
            "Whole framebuffer should be cleared by markAll");
    }
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xAAu, buf[0],
        "Leading canary must be untouched");
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xBBu, buf[kW * kH + 1],
        "Trailing canary must be untouched");
}

// Same bounds guard for the restore sweep.
void test_dirty_grid_partial_edge_restore_writes_in_bounds(void) {
    DirtyGrid g;
    constexpr int kW = 100;
    constexpr int kH = 100;
    (void)g.init(kW, kH);

    static uint8_t buf[kW * kH + 2];
    static uint8_t snap[kW * kH];
    std::memset(buf, 0xFFu, sizeof(buf));
    buf[0] = 0xAAu;
    buf[kW * kH + 1] = 0xBBu;
    uint8_t* fb = buf + 1;
    std::memset(snap, 0x5Au, sizeof(snap));

    g.markAll();
    g.swapAndClear();
    g.restoreFramebuffer8FromPrev(fb, snap, kW, kH);

    for (int i = 0; i < kW * kH; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(0x5Au, fb[i],
            "Whole framebuffer should be restored from the snapshot by markAll");
    }
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xAAu, buf[0],
        "Leading canary must be untouched");
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xBBu, buf[kW * kH + 1],
        "Trailing canary must be untouched");
}

// A rect touching the last valid cell marks it; one starting past the ceiled
// grid marks nothing.
void test_dirty_grid_partial_edge_mark_bounds(void) {
    DirtyGrid g;
    (void)g.init(100, 100);
    g.markRect(99, 99, 1, 1);
    g.swapAndClear();
    TEST_ASSERT_TRUE(g.isPrevDirty(12, 12));

    DirtyGrid g2;
    (void)g2.init(100, 100);
    g2.markRect(104, 104, 4, 4);
    g2.swapAndClear();
    TEST_ASSERT_EQUAL_UINT32(0u, g2.countPrevMarkedCells());
}

// =============================================================================
// main
// =============================================================================

// =============================================================================
// restoreFramebuffer8FromPrev — same sweep as the selective clear, but the
// pixels come from a static-layer snapshot instead of a constant fill.
// Shares forEachPrevSpan() with the clear, so these also guard that refactor.
// =============================================================================

// The restored region must come from the snapshot, and nothing outside it may move.
void test_dirty_grid_restore_framebuffer8_from_prev_one_cell(void) {
    DirtyGrid g;
    (void)g.init(16, 16);
    uint8_t fb[256];
    uint8_t snap[256];
    std::memset(fb, 0x7Fu, sizeof(fb));
    std::memset(snap, 0x11u, sizeof(snap));

    g.markRect(0, 0, 8, 8);
    g.swapAndClear();
    g.restoreFramebuffer8FromPrev(fb, snap, 16, 16);

    TEST_ASSERT_EQUAL_UINT8(0x11u, fb[0]);
    TEST_ASSERT_EQUAL_UINT8(0x11u, fb[7]);
    TEST_ASSERT_EQUAL_UINT8(0x11u, fb[16 * 7 + 7]);
    // Column 8 onwards is outside the cell: still the framebuffer's own content.
    TEST_ASSERT_EQUAL_UINT8(0x7Fu, fb[8]);
    TEST_ASSERT_EQUAL_UINT8(0x7Fu, fb[16 * 15 + 15]);
}

// Per-pixel fidelity: a constant-filled snapshot could hide an offset error,
// so this one gives every pixel a distinct value derived from its position.
void test_dirty_grid_restore_copies_matching_offsets(void) {
    DirtyGrid g;
    constexpr int kW = 24;
    constexpr int kH = 16;
    (void)g.init(kW, kH);
    uint8_t fb[kW * kH];
    uint8_t snap[kW * kH];
    std::memset(fb, 0u, sizeof(fb));
    for (int i = 0; i < kW * kH; ++i) {
        snap[i] = static_cast<uint8_t>(i & 0xFF);
    }

    // Second cell of the second row: pixels x 8..15, y 8..15.
    g.markCell(1, 1);
    g.swapAndClear();
    g.restoreFramebuffer8FromPrev(fb, snap, kW, kH);

    for (int y = 8; y < 16; ++y) {
        for (int x = 8; x < 16; ++x) {
            const int idx = y * kW + x;
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(static_cast<uint8_t>(idx & 0xFF), fb[idx],
                "Restored pixel must come from the same offset in the snapshot");
        }
    }
    TEST_ASSERT_EQUAL_UINT8(0u, fb[0]);
    TEST_ASSERT_EQUAL_UINT8(0u, fb[8]);        // row 0, inside the cell's columns
    TEST_ASSERT_EQUAL_UINT8(0u, fb[8 * kW]);   // row 8, left of the cell
}

// Adjacent cells merge into one span; the merge must not overrun into cell 2.
void test_dirty_grid_restore_row_run_merges_adjacent_cells(void) {
    DirtyGrid g;
    constexpr int kW = 24;
    constexpr int kH = 16;
    (void)g.init(kW, kH);
    uint8_t fb[kW * kH];
    uint8_t snap[kW * kH];
    std::memset(fb, 0xCDu, sizeof(fb));
    std::memset(snap, 0x22u, sizeof(snap));

    g.markCell(0, 0);
    g.markCell(1, 0);
    g.swapAndClear();
    g.restoreFramebuffer8FromPrev(fb, snap, kW, kH);

    for (int x = 0; x < 16; ++x) {
        TEST_ASSERT_EQUAL_UINT8(0x22u, fb[x]);
    }
    for (int x = 16; x < kW; ++x) {
        TEST_ASSERT_EQUAL_UINT8(0xCDu, fb[x]);
    }
    TEST_ASSERT_EQUAL_UINT8(0xCDu, fb[8 * kW]);
}

// A cell starting past the framebuffer width is skipped, not wrapped.
void test_dirty_grid_restore_clamped_to_framebuffer(void) {
    DirtyGrid g;
    constexpr int kGridW = 64;
    constexpr int kFbW = 20;
    constexpr int kH = 8;
    (void)g.init(kGridW, kH);
    uint8_t fb[kFbW * kH];
    uint8_t snap[kFbW * kH];
    std::memset(fb, 0xFFu, sizeof(fb));
    std::memset(snap, 0x33u, sizeof(snap));

    g.markCell(3, 0);  // pixels 24-31, beyond framebuffer width 20
    g.swapAndClear();
    g.restoreFramebuffer8FromPrev(fb, snap, kFbW, kH);

    for (int i = 0; i < kFbW * kH; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xFFu, fb[i],
            "No pixels should change when the marked cell is beyond the framebuffer");
    }
}

// A null snapshot is a no-op, not a crash: StaticLayerSnapshot relies on this
// when its allocation failed.
void test_dirty_grid_restore_null_snapshot_is_noop(void) {
    DirtyGrid g;
    (void)g.init(16, 16);
    uint8_t fb[256];
    std::memset(fb, 0xFFu, sizeof(fb));

    g.markRect(0, 0, 8, 8);
    g.swapAndClear();
    g.restoreFramebuffer8FromPrev(fb, nullptr, 16, 16);

    for (int i = 0; i < 256; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xFFu, fb[i],
            "Buffer should be untouched when snapshot=nullptr");
    }
}

// Uninitialised grid (prev = nullptr) is also a no-op.
void test_dirty_grid_restore_prev_nullptr(void) {
    DirtyGrid g;  // not initialized
    uint8_t fb[64];
    uint8_t snap[64];
    std::memset(fb, 0xFFu, sizeof(fb));
    std::memset(snap, 0x44u, sizeof(snap));

    g.restoreFramebuffer8FromPrev(fb, snap, 16, 16);

    for (int i = 0; i < 64; ++i) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(0xFFu, fb[i],
            "Buffer should be untouched when prev=nullptr");
    }
}

// Nothing marked means nothing restored — the frame where no actor moved.
void test_dirty_grid_restore_no_marked_cells_leaves_framebuffer(void) {
    DirtyGrid g;
    (void)g.init(16, 16);
    uint8_t fb[256];
    uint8_t snap[256];
    std::memset(fb, 0x55u, sizeof(fb));
    std::memset(snap, 0x66u, sizeof(snap));

    g.swapAndClear();  // prev is empty
    g.restoreFramebuffer8FromPrev(fb, snap, 16, 16);

    for (int i = 0; i < 256; ++i) {
        TEST_ASSERT_EQUAL_UINT8(0x55u, fb[i]);
    }
}

// =============================================================================
// Total allocation: prev + curr, each buffer row-padded to whole bytes. These
// are the figures the docs quote, so a geometry/allocation change must show up
// here instead of silently invalidating the published budget.
// =============================================================================

void test_dirty_grid_total_bytes_documented_geometries(void) {
    DirtyGrid g120;
    TEST_ASSERT_TRUE(g120.init(120, 120));
    // 15x15 cells, ceil(15/8)=2 B per row, two buffers: 2*15*2 = 60 B.
    TEST_ASSERT_EQUAL_size_t(60u, g120.getTotalBytes());

    DirtyGrid g240;
    TEST_ASSERT_TRUE(g240.init(240, 240));
    // 30x30 cells, ceil(30/8)=4 B per row, two buffers: 4*30*2 = 240 B.
    TEST_ASSERT_EQUAL_size_t(240u, g240.getTotalBytes());

    DirtyGrid g320;
    TEST_ASSERT_TRUE(g320.init(320, 240));
    // 40x30 cells, ceil(40/8)=5 B per row, two buffers: 5*30*2 = 300 B.
    TEST_ASSERT_EQUAL_size_t(300u, g320.getTotalBytes());
}

void test_dirty_grid_total_bytes_partial_edge_rounds_up(void) {
    DirtyGrid g;
    TEST_ASSERT_TRUE(g.init(121, 121));
    // ceil(121/8)=16 cells per axis: 2 B * 16 rows * 2 buffers = 64 B. A floored
    // 15x15 grid would report 60 B, so this pins the ceil-to-cell padding.
    TEST_ASSERT_EQUAL_UINT8(16, g.getCols());
    TEST_ASSERT_EQUAL_UINT8(16, g.getRows());
    TEST_ASSERT_EQUAL_size_t(64u, g.getTotalBytes());
}

int main() {
    UNITY_BEGIN();

    RUN_TEST(test_dirty_grid_init_grid_size_128);
    RUN_TEST(test_dirty_grid_init_grid_size_240);
    RUN_TEST(test_dirty_grid_mark_cell_swap_prev);
    RUN_TEST(test_dirty_grid_mark_rect_covers_cells);
    RUN_TEST(test_dirty_grid_mark_rect_clipped);
    RUN_TEST(test_dirty_grid_swap_clears_curr_next_frame_pattern);
    RUN_TEST(test_dirty_grid_mark_all);
    RUN_TEST(test_dirty_grid_out_of_bounds_mark_ignored);
    RUN_TEST(test_dirty_grid_mark_rect_invalid_size);
    RUN_TEST(test_dirty_grid_popcount_prev_curr);
    RUN_TEST(test_dirty_grid_clear_framebuffer8_from_prev_one_cell);
    RUN_TEST(test_dirty_grid_clear_framebuffer8_row_run_merges_adjacent_cells);

    // Phase 4: DirtyGrid partial byte path tests
    RUN_TEST(test_dirty_grid_clear_partial_byte_mid_row);
    RUN_TEST(test_dirty_grid_clear_run_spanning_two_bytes);
    RUN_TEST(test_dirty_grid_clear_run_spanning_three_cells);
    RUN_TEST(test_dirty_grid_clear_partial_byte_row_end);
    RUN_TEST(test_dirty_grid_clear_skips_zero_bytes);
    RUN_TEST(test_dirty_grid_clear_clamped_to_framebuffer);
    RUN_TEST(test_dirty_grid_clear_prev_nullptr);

    // restoreFramebuffer8FromPrev (StaticLayerSnapshot's selective restore)
    RUN_TEST(test_dirty_grid_restore_framebuffer8_from_prev_one_cell);
    RUN_TEST(test_dirty_grid_restore_copies_matching_offsets);
    RUN_TEST(test_dirty_grid_restore_row_run_merges_adjacent_cells);
    RUN_TEST(test_dirty_grid_restore_clamped_to_framebuffer);
    RUN_TEST(test_dirty_grid_restore_null_snapshot_is_noop);
    RUN_TEST(test_dirty_grid_restore_prev_nullptr);
    RUN_TEST(test_dirty_grid_restore_no_marked_cells_leaves_framebuffer);

    // Partial edge cell coverage (non-multiple-of-8 logical surface)
    RUN_TEST(test_dirty_grid_init_partial_edge_rounds_up);
    RUN_TEST(test_dirty_grid_mark_rect_marks_partial_edge_cell);
    RUN_TEST(test_dirty_grid_clear_covers_partial_corner);
    RUN_TEST(test_dirty_grid_restore_covers_partial_corner);

    // Reviewer-requested partial-edge probes
    RUN_TEST(test_dirty_grid_init_cell_limit_is_ceiled);
    RUN_TEST(test_dirty_grid_partial_edge_clear_writes_in_bounds);
    RUN_TEST(test_dirty_grid_partial_edge_restore_writes_in_bounds);
    RUN_TEST(test_dirty_grid_partial_edge_mark_bounds);

    // Total allocation (prev + curr) matches the documented RAM figures
    RUN_TEST(test_dirty_grid_total_bytes_documented_geometries);
    RUN_TEST(test_dirty_grid_total_bytes_partial_edge_rounds_up);

    return UNITY_END();
}
