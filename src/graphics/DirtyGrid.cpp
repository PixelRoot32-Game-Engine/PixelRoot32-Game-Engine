/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */
#include "graphics/DirtyGrid.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <new>
#include <utility>

namespace pixelroot32::graphics {

namespace {

inline int divFloorNonneg(int v, int d) {
    assert(v >= 0 && d > 0);
    return v / d;
}

}  // namespace

DirtyGrid::~DirtyGrid() {
    freeBuffers();
}

DirtyGrid::DirtyGrid(DirtyGrid&& other) noexcept
    : cols(other.cols),
      rows(other.rows),
      prev(other.prev),
      curr(other.curr),
      fullDirty(other.fullDirty),
      byteCount(other.byteCount),
      currMarkedCount_(other.currMarkedCount_),
      prevMarkedCount_(other.prevMarkedCount_) {
    other.cols             = 0;
    other.rows             = 0;
    other.prev             = nullptr;
    other.curr             = nullptr;
    other.fullDirty        = false;
    other.byteCount        = 0;
    other.currMarkedCount_ = 0;
    other.prevMarkedCount_ = 0;
}

DirtyGrid& DirtyGrid::operator=(DirtyGrid&& other) noexcept {
    if (this != &other) {
        freeBuffers();
        cols             = other.cols;
        rows             = other.rows;
        prev             = other.prev;
        curr             = other.curr;
        fullDirty        = other.fullDirty;
        byteCount        = other.byteCount;
        currMarkedCount_ = other.currMarkedCount_;
        prevMarkedCount_ = other.prevMarkedCount_;
        other.cols             = 0;
        other.rows             = 0;
        other.prev             = nullptr;
        other.curr             = nullptr;
        other.fullDirty        = false;
        other.byteCount        = 0;
        other.currMarkedCount_ = 0;
        other.prevMarkedCount_ = 0;
    }
    return *this;
}

size_t DirtyGrid::bytesForGrid(uint8_t c, uint8_t r) {
    const uint32_t bytesPerRow = (static_cast<uint32_t>(c) + 7u) >> 3u;
    return static_cast<size_t>(bytesPerRow * r);
}

void DirtyGrid::freeBuffers() {
    delete[] prev;
    delete[] curr;
    prev             = nullptr;
    curr             = nullptr;
    cols             = 0;
    rows             = 0;
    byteCount        = 0;
    currMarkedCount_ = 0;
    prevMarkedCount_ = 0;
}

bool DirtyGrid::init(int screenW, int screenH) {
    assert(screenW > 0 && screenH > 0);
    freeBuffers();
    // Round up so the grid covers a partial edge cell: the span sweep clips it
    // against the framebuffer, and partial present would otherwise never send
    // the right/bottom strip that falls outside the floored cell count.
    const int c = (screenW + static_cast<int>(CELL_W) - 1) / static_cast<int>(CELL_W);
    const int r = (screenH + static_cast<int>(CELL_H) - 1) / static_cast<int>(CELL_H);
    if (c > 255 || r > 255) {
        return false;
    }
    cols = static_cast<uint8_t>(c);
    rows = static_cast<uint8_t>(r);
    byteCount       = bytesForGrid(cols, rows);
    prev            = new (std::nothrow) uint8_t[byteCount];
    curr            = new (std::nothrow) uint8_t[byteCount];
    if (!prev || !curr) {
        freeBuffers();
        return false;
    }
    std::memset(prev, 0, byteCount);
    std::memset(curr, 0, byteCount);
    fullDirty        = false;
    currMarkedCount_ = 0;
    prevMarkedCount_ = 0;
    return true;
}

void DirtyGrid::markCell(uint8_t cx, uint8_t cy) {
    if (cx >= cols || cy >= rows || !curr) {
        return;
    }
    setBit(curr, cx, cy);
}

void DirtyGrid::markRect(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0 || !curr || cols == 0 || rows == 0) {
        return;
    }
    const int maxPxX = static_cast<int>(cols) * static_cast<int>(CELL_W) - 1;
    const int maxPxY = static_cast<int>(rows) * static_cast<int>(CELL_H) - 1;
    int       x1     = std::max(0, x);
    int       y1     = std::max(0, y);
    int       x2     = std::min(maxPxX, x + w - 1);
    int       y2     = std::min(maxPxY, y + h - 1);
    if (x1 > x2 || y1 > y2) {
        return;
    }
    const uint8_t cx0 = static_cast<uint8_t>(divFloorNonneg(x1, static_cast<int>(CELL_W)));
    const uint8_t cy0 = static_cast<uint8_t>(divFloorNonneg(y1, static_cast<int>(CELL_H)));
    const uint8_t cx1 = static_cast<uint8_t>(divFloorNonneg(x2, static_cast<int>(CELL_W)));
    const uint8_t cy1 = static_cast<uint8_t>(divFloorNonneg(y2, static_cast<int>(CELL_H)));
    for (uint8_t cy = cy0; cy <= cy1; ++cy) {
        for (uint8_t cx = cx0; cx <= cx1; ++cx) {
            setBit(curr, cx, cy);
        }
    }
}

bool DirtyGrid::isPrevDirty(uint8_t cx, uint8_t cy) const {
    if (cx >= cols || cy >= rows || !prev) {
        return false;
    }
    return getBit(prev, cx, cy);
}

bool DirtyGrid::intersectsPrevDirty(int x, int y, int w, int h) const {
    if (fullDirty) {
        return true;
    }
    if (w <= 0 || h <= 0 || !prev || cols == 0 || rows == 0) {
        return false;
    }
    const int maxPxX = static_cast<int>(cols) * static_cast<int>(CELL_W) - 1;
    const int maxPxY = static_cast<int>(rows) * static_cast<int>(CELL_H) - 1;
    const int x1     = std::max(0, x);
    const int y1     = std::max(0, y);
    const int x2     = std::min(maxPxX, x + w - 1);
    const int y2     = std::min(maxPxY, y + h - 1);
    if (x1 > x2 || y1 > y2) {
        return false;
    }
    const uint8_t cx0 = static_cast<uint8_t>(divFloorNonneg(x1, static_cast<int>(CELL_W)));
    const uint8_t cy0 = static_cast<uint8_t>(divFloorNonneg(y1, static_cast<int>(CELL_H)));
    const uint8_t cx1 = static_cast<uint8_t>(divFloorNonneg(x2, static_cast<int>(CELL_W)));
    const uint8_t cy1 = static_cast<uint8_t>(divFloorNonneg(y2, static_cast<int>(CELL_H)));
    for (uint8_t cy = cy0; cy <= cy1; ++cy) {
        for (uint8_t cx = cx0; cx <= cx1; ++cx) {
            if (getBit(prev, cx, cy)) {
                return true;
            }
        }
    }
    return false;
}

void DirtyGrid::swapAndClear() {
    if (!prev || !curr) {
        return;
    }
    std::swap(prev, curr);
    prevMarkedCount_ = currMarkedCount_;
    std::memset(curr, 0, byteCount);
    currMarkedCount_ = 0;
}

void DirtyGrid::markAll() {
    fullDirty = true;
    if (curr && byteCount > 0) {
        std::memset(curr, 0xFF, byteCount);
        currMarkedCount_ = totalCellCount();
    }
}

void DirtyGrid::setBit(uint8_t* buf, uint8_t cx, uint8_t cy) {
    const uint32_t bytesPerRow = (static_cast<uint32_t>(cols) + 7u) >> 3u;
    const size_t   b           = static_cast<size_t>(cy) * bytesPerRow + (cx >> 3);
    const uint8_t  mask        = static_cast<uint8_t>(1u << (cx & 7u));
    if (buf == curr && !(buf[b] & mask)) {
        ++currMarkedCount_;
    }
    buf[b] |= mask;
}

bool DirtyGrid::getBit(const uint8_t* buf, uint8_t cx, uint8_t cy) const {
    const uint32_t bytesPerRow = (static_cast<uint32_t>(cols) + 7u) >> 3u;
    const size_t   b           = static_cast<size_t>(cy) * bytesPerRow + (cx >> 3);
    const uint8_t  mask        = static_cast<uint8_t>(1u << (cx & 7u));
    return (buf[b] & mask) != 0;
}

uint32_t DirtyGrid::popcountBuffer(const uint8_t* buf, size_t nbytes) {
    uint32_t n = 0;
    const uint8_t* end = buf + nbytes;
    while (buf < end) {
        n += __builtin_popcount(*buf);
        ++buf;
    }
    return n;
}

uint32_t DirtyGrid::countPrevMarkedCells() const {
    return prevMarkedCount_;
}

uint32_t DirtyGrid::countCurrMarkedCells() const {
    return currMarkedCount_;
}

uint32_t DirtyGrid::totalCellCount() const {
    return static_cast<uint32_t>(cols) * static_cast<uint32_t>(rows);
}

bool DirtyGrid::isCurrMarked(uint8_t cx, uint8_t cy) const {
    if (!curr || cx >= cols || cy >= rows) {
        return false;
    }
    return getBit(curr, cx, cy);
}

namespace {

/**
 * @brief Walks every `prev`-marked cell, merging contiguous cells on a
 *        scanline into one horizontal span, and hands each span to `applySpan`.
 *
 * Factored out of clearFramebuffer8FromPrev() when the restore variant landed.
 * The sweep is fiddly -- a bit-per-cell bitmap, a fast path for fully-set
 * bytes, and clipping against a framebuffer that need not be a multiple of the
 * cell size -- and having two copies of it drift apart is a far worse outcome
 * than one indirection the compiler inlines away. `applySpan` is a template
 * parameter rather than a function pointer precisely so it does: both callers
 * below lower to the same loop they had before, with their own memset/memcpy
 * inlined at the span site.
 *
 * @param applySpan Called as `applySpan(py, px, widthPixels, heightRows)` with
 *                  a span already clipped to the framebuffer.
 */
template <typename SpanOp>
void forEachPrevSpan(const uint8_t* prev, uint8_t cols, uint8_t rows,
                     int framebufferWidth, int framebufferHeight,
                     SpanOp applySpan) {
    const size_t bytesPerRow = (cols + 7u) >> 3u;

    for (uint8_t cy = 0; cy < rows; ++cy) {
        const int py = static_cast<int>(cy) * static_cast<int>(DirtyGrid::CELL_H);
        if (py >= framebufferHeight) {
            break;
        }
        const int rowH = std::min(static_cast<int>(DirtyGrid::CELL_H), framebufferHeight - py);

        size_t byteIdx = static_cast<size_t>(cy) * bytesPerRow;
        uint8_t cx = 0;

        while (byteIdx <= static_cast<size_t>(cy + 1) * bytesPerRow - 1 && cx < cols) {
            if (prev[byteIdx] == 0) {
                cx = static_cast<uint8_t>(std::min(static_cast<int>(cx) + 8, static_cast<int>(cols)));
                ++byteIdx;
                if (byteIdx >= static_cast<size_t>(cy + 1) * bytesPerRow) {
                    break;
                }
                continue;
            }

            const uint8_t bits = prev[byteIdx];
            const int localCx = static_cast<int>(cx);

            if (bits == 0xFF) {
                int runStart = localCx;
                int runEnd = localCx;

                size_t nextByteIdx = byteIdx + 1;
                while (nextByteIdx < static_cast<size_t>(cy + 1) * bytesPerRow && prev[nextByteIdx] == 0xFF) {
                    runEnd += 8;
                    ++nextByteIdx;
                }
                runEnd += 7;
                int actualRunEnd = std::min(runEnd, static_cast<int>(cols) - 1);
                cx = static_cast<uint8_t>(std::min(runEnd + 1, static_cast<int>(cols)));
                byteIdx = nextByteIdx;

                const int px = runStart * static_cast<int>(DirtyGrid::CELL_W);
                if (px >= framebufferWidth) {
                    continue;
                }
                int spanCells = actualRunEnd - runStart + 1;
                int wpixels = spanCells * static_cast<int>(DirtyGrid::CELL_W);
                if (px + wpixels > framebufferWidth) {
                    wpixels = framebufferWidth - px;
                }
                if (wpixels > 0) {
                    applySpan(py, px, wpixels, rowH);
                }
            } else {
                int pos = localCx;
                const int maxPos = std::min(localCx + 8, static_cast<int>(cols));
                while (pos < maxPos) {
                    while (pos < maxPos && (bits & (1u << (pos & 7))) == 0) {
                        ++pos;
                    }
                    if (pos >= maxPos) {
                        break;
                    }
                    int runStart = pos;
                    int runStartPx = runStart * static_cast<int>(DirtyGrid::CELL_W);
                    while (pos < maxPos && (bits & (1u << (pos & 7))) != 0) {
                        ++pos;
                    }
                    int spanCells = pos - runStart;

                    if (runStartPx < framebufferWidth) {
                        int wpixels = spanCells * static_cast<int>(DirtyGrid::CELL_W);
                        if (runStartPx + wpixels > framebufferWidth) {
                            wpixels = framebufferWidth - runStartPx;
                        }
                        if (wpixels > 0) {
                            applySpan(py, runStartPx, wpixels, rowH);
                        }
                    }
                }
                ++byteIdx;
                cx = static_cast<uint8_t>(std::min(static_cast<int>(cx) + 8, static_cast<int>(cols)));
            }
            if (byteIdx >= static_cast<size_t>(cy + 1) * bytesPerRow) {
                break;
            }
        }
    }
}

}  // namespace

void DirtyGrid::clearFramebuffer8FromPrev(uint8_t* fb,
                                          int framebufferWidth,
                                          int framebufferHeight,
                                          uint8_t fillByte) const {
    if (!fb || !prev || cols == 0 || rows == 0) {
        return;
    }

    forEachPrevSpan(prev, cols, rows, framebufferWidth, framebufferHeight,
                    [fb, framebufferWidth, fillByte](int py, int px, int wpixels, int rowH) {
                        uint8_t* rowPtr = fb + py * framebufferWidth + px;
                        for (int r = 0; r < rowH; ++r) {
                            std::memset(rowPtr + r * framebufferWidth, fillByte,
                                        static_cast<size_t>(wpixels));
                        }
                    });
}

void DirtyGrid::restoreFramebuffer8FromPrev(uint8_t* fb,
                                            const uint8_t* snapshot,
                                            int framebufferWidth,
                                            int framebufferHeight) const {
    if (!fb || !snapshot || !prev || cols == 0 || rows == 0) {
        return;
    }

    forEachPrevSpan(prev, cols, rows, framebufferWidth, framebufferHeight,
                    [fb, snapshot, framebufferWidth](int py, int px, int wpixels, int rowH) {
                        const size_t offset = static_cast<size_t>(py) *
                                                  static_cast<size_t>(framebufferWidth) +
                                              static_cast<size_t>(px);
                        uint8_t* dstRow = fb + offset;
                        const uint8_t* srcRow = snapshot + offset;
                        for (int r = 0; r < rowH; ++r) {
                            std::memcpy(dstRow + r * framebufferWidth,
                                        srcRow + r * framebufferWidth,
                                        static_cast<size_t>(wpixels));
                        }
                    });
}

}  // namespace pixelroot32::graphics
