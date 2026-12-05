/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */

#include "graphics/PresentBands.h"

#include <climits>

namespace pixelroot32::graphics {

namespace {

/// Cell rows the builder can address without a heap allocation. 64 cells of
/// 8 px is 512 rows, i.e. more than any panel this engine drives.
constexpr int kMaxCellRows = 64;

/// True when any cell of this cell row was painted this frame or the last one.
bool rowTouched(const DirtyGrid& grid, int cy) {
    const int cols = grid.getCols();
    for (int cx = 0; cx < cols; ++cx) {
        const auto cell = static_cast<uint8_t>(cx);
        const auto row = static_cast<uint8_t>(cy);
        if (grid.isCurrMarked(cell, row) || grid.isPrevDirty(cell, row)) {
            return true;
        }
    }
    return false;
}

}  // namespace

bool buildPresentBands(const DirtyGrid& grid, int logicalHeight, PresentBands& out) {
    out.count = 0;
    out.rows = 0;

    if (logicalHeight <= 0 || grid.isFullDirty()) {
        return false;
    }

    const int cellRows = grid.getRows();
    const int cellCols = grid.getCols();
    if (cellRows <= 0 || cellCols <= 0 || cellRows > kMaxCellRows) {
        return false;
    }

    bool touched[kMaxCellRows] = {};
    bool any = false;
    int coveredRows = 0;

    for (int cy = 0; cy < cellRows; ++cy) {
        touched[cy] = rowTouched(grid, cy);
        if (!touched[cy]) {
            continue;
        }
        any = true;
        const int top = cy * DirtyGrid::CELL_H;
        const int height = (top + DirtyGrid::CELL_H <= logicalHeight)
                               ? DirtyGrid::CELL_H
                               : (logicalHeight - top);
        coveredRows += (height > 0) ? height : 0;
    }

    if (!any) {
        return false;
    }
    if (static_cast<float>(coveredRows) >=
        PresentBands::kFullFrameThreshold * static_cast<float>(logicalHeight)) {
        return false;
    }

    // Build in a full-height workspace first: a frame can touch every other cell
    // row, which is far more runs than `kMaxBands` holds. The collapse below is
    // what fits them into the output array.
    RowSpan raw[kMaxCellRows];
    int rawCount = 0;

    for (int cy = 0; cy < cellRows; ++cy) {
        if (!touched[cy]) {
            continue;
        }
        int last = cy;
        while (last + 1 < cellRows && touched[last + 1]) {
            ++last;
        }
        const int y0 = cy * DirtyGrid::CELL_H;
        int y1 = (last + 1) * DirtyGrid::CELL_H;
        if (y1 > logicalHeight) {
            y1 = logicalHeight;
        }
        raw[rawCount].y0 = static_cast<uint16_t>(y0);
        raw[rawCount].y1 = static_cast<uint16_t>(y1);
        ++rawCount;
        cy = last;
    }

    // Too many pieces: fold the closest neighbours together. Each merge costs
    // the gap's rows on the wire and saves one address window, so the smallest
    // gap goes first.
    while (rawCount > PresentBands::kMaxBands) {
        int best = 0;
        int bestGap = INT_MAX;
        for (int i = 0; i + 1 < rawCount; ++i) {
            const int gap = static_cast<int>(raw[i + 1].y0) - static_cast<int>(raw[i].y1);
            if (gap < bestGap) {
                bestGap = gap;
                best = i;
            }
        }
        raw[best].y1 = raw[best + 1].y1;
        for (int i = best + 1; i + 1 < rawCount; ++i) {
            raw[i] = raw[i + 1];
        }
        --rawCount;
    }

    for (int i = 0; i < rawCount; ++i) {
        out.spans[i] = raw[i];
        out.rows += static_cast<int>(raw[i].y1) - static_cast<int>(raw[i].y0);
    }
    out.count = rawCount;
    return out.count > 0;
}

}  // namespace pixelroot32::graphics
