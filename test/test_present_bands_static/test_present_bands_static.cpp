/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 *
 * The pixel test for the banded present on frames that rewrite the framebuffer
 * outside the dirty marks: a `LayerType::Static` tilemap, and the static-layer
 * cache that memcpys its snapshot over the whole buffer.
 *
 * The surface below keeps the framebuffer (what the renderer drew) apart from
 * the panel (what each present actually sent), so a row the bands skipped keeps
 * the previous frame's pixels on the panel and the comparison fails on pixels,
 * not on a comment.
 *
 * Runs in [env:native_test_partial_present]: the banded present is compiled out
 * everywhere else, which is why this suite lives outside test/unit (that filter
 * belongs to native_test, where presentPartial() is a no-op).
 */

#include <unity.h>

#include "../test_config.h"
#include "../mocks/MockDrawSurface.h"
#include "graphics/Color.h"
#include "graphics/DisplayConfig.h"
#include "graphics/Renderer.h"
#include "graphics/StaticTilemapLayerCache.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

using namespace pixelroot32::graphics;

#ifndef PIXELROOT32_ENABLE_PARTIAL_PRESENT
#error "test_present_bands_static needs -D PIXELROOT32_ENABLE_PARTIAL_PRESENT=1"
#endif

#if !PIXELROOT32_ENABLE_PARTIAL_PRESENT
#error "this suite only asserts anything with the banded present compiled in"
#endif

namespace {

constexpr int kW = 64;
constexpr int kH = 64;
constexpr int kTile = 8;
constexpr int kMapSide = kW / kTile;  // 8x8 tiles cover the whole surface.

/// The logical framebuffer: one byte per pixel, as the TFT_eSPI driver's sprite.
uint8_t gFrameBuffer[kW * kH];

/// Movers are 1x1 cell so their bands can never cover the whole frame.
constexpr int kMoverSide = kTile;
constexpr uint16_t kMoverColor = 0xF800u;  // RGB565 red.

/// 4bpp tiles: value 0 is transparent, so the two used tiles pick entries 1 and
/// 2 of the palette below and resolve to different colours.
uint8_t gTileOnes[kTile * kTile / 2];
uint8_t gTileTwos[kTile * kTile / 2];

const Color kTilePalette[3] = { Color::Black, Color::White, Color::Red };

const Sprite4bpp kTiles[3] = {
    { nullptr, nullptr, 0, 0, 0 },
    { gTileOnes, kTilePalette, kTile, kTile, 3 },
    { gTileTwos, kTilePalette, kTile, kTile, 3 },
};

uint8_t gIndicesA[kMapSide * kMapSide];
uint8_t gIndicesB[kMapSide * kMapSide];

/// The TFT_eSprite 8bpp packing (RRRGGGBB), restated so the test does not lean
/// on the engine's copy of it.
uint8_t pack565(uint16_t c) {
    return static_cast<uint8_t>(((c & 0xE000) >> 8) | ((c & 0x0700) >> 6) |
                                ((c & 0x0018) >> 3));
}

/// A surface that models the panel: presents copy rows from the framebuffer,
/// everything else is recorded and blitted the way the driver would.
class PanelSurface : public MockDrawSurface {
public:
    std::vector<uint8_t> panel;
    int fullPresents = 0;  ///< sendBuffer()/present() calls.
    int bandPresents = 0;  ///< presentBands() calls.

    void init() override { panel.assign(gFrameBuffer, gFrameBuffer + kW * kH); }

    void sendBuffer() override {
        std::memcpy(panel.data(), gFrameBuffer, panel.size());
        ++fullPresents;
    }

    void present() override { sendBuffer(); }

    void presentBands(const RowSpan* spans, int count) override {
        for (int i = 0; i < count; ++i) {
            for (int y = spans[i].y0; y < spans[i].y1 && y < kH; ++y) {
                std::memcpy(panel.data() + y * kW, gFrameBuffer + y * kW, kW);
            }
        }
        ++bandPresents;
    }

    void drawFilledRectangle(int x, int y, int w, int h, uint16_t color) override {
        MockDrawSurface::drawFilledRectangle(x, y, w, h, color);
        const uint8_t packed = pack565(color);
        for (int row = y; row < y + h; ++row) {
            if (row < 0 || row >= kH) {
                continue;
            }
            for (int col = x; col < x + w; ++col) {
                if (col < 0 || col >= kW) {
                    continue;
                }
                gFrameBuffer[row * kW + col] = packed;
            }
        }
    }
};

struct Harness {
    PanelSurface* surface = nullptr;
    std::unique_ptr<Renderer> renderer;
    StaticTilemapLayerCache cache;
};

void build(Harness& h) {
    auto surface = std::make_unique<PanelSurface>();
    h.surface = surface.get();
    surface->setSpriteBuffer(gFrameBuffer, sizeof(gFrameBuffer));

    DisplayConfig config = PIXELROOT32_CUSTOM_DISPLAY(surface.release(), kW, kH);
    h.renderer = std::make_unique<Renderer>(std::move(config));
    h.renderer->init();
}

TileMap4bpp mapOver(uint8_t* indices) {
    TileMap4bpp map = {};
    map.indices = indices;
    map.width = kMapSide;
    map.height = kMapSide;
    map.tiles = kTiles;
    map.tileWidth = kTile;
    map.tileHeight = kTile;
    map.tileCount = 3;
    map.runtimeMask = nullptr;
    return map;
}

/// The whole frame, as Engine::run() presents it: bands when the renderer says
/// they are safe, the full window otherwise.
void present(Harness& h) {
    if (!h.renderer->presentPartial()) {
        h.surface->present();
    }
}

void drawMover(Harness& h, int x, int y) {
    h.renderer->drawFilledRectangle(x, y, kMoverSide, kMoverSide, Color::White);
}

int differingPixels(const Harness& h) {
    int differing = 0;
    for (size_t i = 0; i < h.surface->panel.size(); ++i) {
        if (h.surface->panel[i] != gFrameBuffer[i]) {
            ++differing;
        }
    }
    return differing;
}

/// The banded present must never be what makes the panel and the framebuffer
/// disagree: whatever rows changed, the panel has to end up showing them.
void assertPanelMatchesFrame(Harness& h, const char* frame) {
    const int differing = differingPixels(h);
    if (differing != 0) {
        TEST_FAIL_MESSAGE(frame);
    }
    TEST_ASSERT_EQUAL_INT(0, differing);
}

/**
 * One frame of a scene that draws its world through StaticTilemapLayerCache.
 *
 * The order is the engine's: advise, beginFrame, the cache draws (memcpy when
 * hot, rebuild when the camera sample moved), the game draws its mover, present.
 */
void runCachedFrame(Harness& h, const TileMap4bpp* map, int cameraX, int moverX, int moverY) {
    const TileMap4bppDrawSpec layers[1] = { { map, 0, 0 } };
    h.cache.adviseFramebufferBeforeBeginFrame(*h.renderer, cameraX, 0, layers, 1, nullptr, 0);
    h.renderer->beginFrame();
    h.cache.draw(*h.renderer, cameraX, 0, layers, 1, nullptr, 0);
    drawMover(h, moverX, moverY);
    present(h);
}

/// The same frame for a scene that draws its static layer itself, with no
/// cache: a plain `drawTileMap(..., LayerType::Static)`.
void runPlainFrame(Harness& h, const TileMap4bpp& map, int moverX, int moverY) {
    h.renderer->beginFrame();
    h.renderer->drawTileMap(map, 0, 0, LayerType::Static);
    drawMover(h, moverX, moverY);
    present(h);
}

}  // namespace

void setUp(void) {
    test_setup();
    std::memset(gTileOnes, 0x11, sizeof(gTileOnes));
    std::memset(gTileTwos, 0x22, sizeof(gTileTwos));
    std::memset(gIndicesA, 1, sizeof(gIndicesA));
    std::memset(gIndicesB, 2, sizeof(gIndicesB));
    std::memset(gFrameBuffer, 0, sizeof(gFrameBuffer));

    initBackgroundPaletteSlots();
    setBackgroundPaletteSlot(0, PaletteType::NES);
}

void tearDown(void) {
    test_teardown();
}

/**
 * The cache path: hot frames restore an unchanged snapshot and may present in
 * bands; the frame that rebuilds it repaints the world and must send every row
 * it rewrote.
 */
void test_present_bands_static_cache_rebuild_presents_rewritten_rows(void) {
    Harness h;
    build(h);
    TEST_ASSERT_TRUE(h.cache.allocateForLogicalSize(kW, kH));

    TileMap4bpp map = mapOver(gIndicesA);

    // 1. Cold cache: beginFrame clears the whole framebuffer, so the bands are
    //    refused and every row goes out.
    runCachedFrame(h, &map, 0, 8, 8);
    assertPanelMatchesFrame(h, "cold frame diverged");
    TEST_ASSERT_EQUAL_INT(1, h.surface->fullPresents);
    TEST_ASSERT_EQUAL_INT(0, h.surface->bandPresents);

    // 2. Cache hot, camera still: the cache memcpys its snapshot over the whole
    //    framebuffer, which restores the same pixels the panel is already
    //    showing, and only the mover is marked. Bands cover exactly that.
    runCachedFrame(h, &map, 0, 24, 8);
    assertPanelMatchesFrame(h, "cache-hot frame diverged");
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, h.surface->bandPresents,
                                  "a frame that only restores the snapshot should still band");
    TEST_ASSERT_EQUAL_INT(1, h.surface->fullPresents);

    // 3. Camera moves: the cache rebuilds and repaints the world with different
    //    content, marking no cells. Those rows must reach the panel too, or the
    //    world stays at the old camera.
    TileMap4bpp moved = mapOver(gIndicesB);
    runCachedFrame(h, &moved, 16, 40, 16);
    assertPanelMatchesFrame(h, "rebuilt-static frame diverged");
    TEST_ASSERT_EQUAL_INT_MESSAGE(2, h.surface->fullPresents,
                                  "a rebuilt static layer has to present the whole frame");
    TEST_ASSERT_EQUAL_INT(1, h.surface->bandPresents);
}

/**
 * The same invariant without the cache: a scene that hands its world to
 * `drawTileMap(..., LayerType::Static)` itself paints rows it never marks, so a
 * frame where that image changed cannot be presented in bands either.
 */
void test_present_bands_plain_static_layer_presents_rewritten_rows(void) {
    Harness h;
    build(h);

    TileMap4bpp map = mapOver(gIndicesA);
    runPlainFrame(h, map, 8, 8);
    assertPanelMatchesFrame(h, "first plain frame diverged");
    TEST_ASSERT_EQUAL_INT(1, h.surface->fullPresents);

    runPlainFrame(h, map, 24, 8);
    assertPanelMatchesFrame(h, "plain static redraw diverged");
    TEST_ASSERT_EQUAL_INT(0, h.surface->bandPresents);
    TEST_ASSERT_EQUAL_INT(2, h.surface->fullPresents);
}

/**
 * Control: a frame that draws only dynamics keeps the bands. Without this the
 * suite would pass by disabling the banded present everywhere.
 */
void test_present_bands_still_band_a_dynamic_only_frame(void) {
    Harness h;
    build(h);
    TEST_ASSERT_TRUE(h.cache.allocateForLogicalSize(kW, kH));

    TileMap4bpp map = mapOver(gIndicesA);
    runCachedFrame(h, &map, 0, 8, 8);  // cold: full present, framebuffer seeded

    // Dynamic-only frame: the cache still memcpys the unchanged snapshot, and
    // the mover moves one cell down.
    runCachedFrame(h, &map, 0, 8, 16);
    assertPanelMatchesFrame(h, "dynamic-only frame diverged");
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, h.surface->bandPresents,
                                  "a dynamic-only frame is what the bands exist for");
    TEST_ASSERT_EQUAL_INT(1, h.surface->fullPresents);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_present_bands_static_cache_rebuild_presents_rewritten_rows);
    RUN_TEST(test_present_bands_plain_static_layer_presents_rewritten_rows);
    RUN_TEST(test_present_bands_still_band_a_dynamic_only_frame);
    return UNITY_END();
}
