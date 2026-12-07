/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 *
 * Semantics of the debug pixel counter (P6/P7 measurement).
 *
 * `decoded` is every source pixel the inner loop examined, transparent ones and
 * screen-clipped ones included. `written` is every pixel that reached the
 * framebuffer. The gap is the work a span clamp (P6) or a run table (P7) would
 * remove, so these tests pin the gap itself, not just the totals:
 *
 * - a fully on-screen sprite decodes its bbox and writes only its opaque pixels
 * - a sprite straddling the edge keeps decoding the clipped columns
 * - a row span table narrows what is decoded
 * - a tilemap blit is attributed to Tilemap, never to the sprite families
 *
 * The counter only exists with PIXELROOT32_ENABLE_PIXEL_COUNTER=1, which is
 * what [env:native_test_pixel_counter] provides. Building this suite without
 * the flag is a configuration error, not a skip: an empty suite that passes
 * would be worse than no suite.
 */

#include <unity.h>
#include "../test_config.h"

#if !PIXELROOT32_ENABLE_PIXEL_COUNTER
#error "test_pixel_counter must run with PIXELROOT32_ENABLE_PIXEL_COUNTER=1"
#endif

#include "graphics/Renderer.h"
#include "graphics/Color.h"
#include "graphics/DisplayConfig.h"
#include "graphics/PixelCounter.h"
#include "../mocks/MockDrawSurface.h"

#include <cstdint>
#include <cstring>
#include <memory>

using namespace pixelroot32::graphics;

namespace {

constexpr int kFbWidth = 32;
constexpr int kFbHeight = 32;

uint8_t gFrameBuffer[kFbWidth * kFbHeight];

/// 16 distinct RGB565 entries; index 0 is transparent in the 2bpp/4bpp paths.
const uint16_t kPalette[16] = {
    0x0000u, 0xF800u, 0x07E0u, 0x001Fu,
    0xFFE0u, 0xF81Fu, 0x07FFu, 0xFFFFu,
    0x8410u, 0xC618u, 0x7BEFu, 0x39E7u,
    0xFC00u, 0x03E0u, 0x0018u, 0xE01Fu,
};

/// Identity mapping: sprite palette entry i resolves to kPalette[i].
const Color kIdentityMapping[16] = {
    static_cast<Color>(0),  static_cast<Color>(1),  static_cast<Color>(2),  static_cast<Color>(3),
    static_cast<Color>(4),  static_cast<Color>(5),  static_cast<Color>(6),  static_cast<Color>(7),
    static_cast<Color>(8),  static_cast<Color>(9),  static_cast<Color>(10), static_cast<Color>(11),
    static_cast<Color>(12), static_cast<Color>(13), static_cast<Color>(14), static_cast<Color>(15),
};

/// One 4bpp row is packed low-nibble-first: byte n holds pixels 2n and 2n+1.
uint8_t nibblePair(uint8_t evenPixel, uint8_t oddPixel) {
    return static_cast<uint8_t>((evenPixel & 0x0Fu) | ((oddPixel & 0x0Fu) << 4));
}

/// Renderer wired to a MockDrawSurface exposing gFrameBuffer as the 8bpp target.
struct Harness {
    std::unique_ptr<Renderer> renderer;

    Harness() {
        auto mock = std::make_unique<MockDrawSurface>();
        MockDrawSurface* mockRaw = mock.get();
        mockRaw->setSpriteBuffer(gFrameBuffer, sizeof(gFrameBuffer));

        DisplayConfig config =
            PIXELROOT32_CUSTOM_DISPLAY(mock.release(), kFbWidth, kFbHeight);
        renderer = std::make_unique<Renderer>(std::move(config));
        renderer->init();
        renderer->beginFrame();
    }
};

void assertCounts(PixelSource source, uint32_t decoded, uint32_t written) {
    const PixelCounts counts = getPixelCounts(source);
    TEST_ASSERT_EQUAL_UINT32(decoded, counts.decoded);
    TEST_ASSERT_EQUAL_UINT32(written, counts.written);
}

}  // namespace

void setUp(void) {
    setDualCustomPalette(kPalette, kPalette);
    resetPixelCounts();
    std::memset(gFrameBuffer, 0, sizeof(gFrameBuffer));
}

void tearDown(void) {
    resetPixelCounts();
}

/**
 * @brief A fully on-screen 1bpp sprite decodes its bbox and writes set bits.
 *
 * Row 0 is 0b10101010 (four opaque pixels); row 1 is all zero and the blit
 * skips its column scan entirely, so it contributes nothing to `decoded`.
 */
void test_1bpp_fully_on_screen_counts_bbox_and_set_bits(void) {
    const uint16_t data[] = {0b10101010u, 0x0000u};
    const Sprite sprite = {data, 8, 2};

    Harness h;
    h.renderer->drawSprite(sprite, 0, 0, Color::White, false);

    assertCounts(PixelSource::Sprite1bpp, 8, 4);
}

/**
 * @brief Clipped columns are still decoded: that is exactly the P6 waste.
 *
 * Drawing the same sprite four pixels off-screen keeps decoding all eight
 * columns of the row but writes only the two that land on the panel.
 */
void test_1bpp_clipped_columns_are_decoded_not_written(void) {
    const uint16_t data[] = {0b10101010u, 0x0000u};
    const Sprite sprite = {data, 8, 2};

    Harness h;
    h.renderer->drawSprite(sprite, -4, 0, Color::White, false);

    assertCounts(PixelSource::Sprite1bpp, 8, 2);
}

/// 2bpp: four pixels per byte, LSB = leftmost; index 0 is transparent.
void test_2bpp_counts_transparent_pixels_as_decoded(void) {
    const uint8_t data[] = {0xE1u};  // pixels 1, 0, 2, 3
    const Sprite2bpp sprite = {data, kIdentityMapping, 4, 1, 4};

    Harness h;
    h.renderer->drawSprite(sprite, 0, 0, false);

    assertCounts(PixelSource::Sprite2bpp, 4, 3);
}

/// 4bpp: same rule, with a transparent nibble in the middle of the row.
void test_4bpp_counts_transparent_pixels_as_decoded(void) {
    const uint8_t data[] = {nibblePair(1, 0), nibblePair(2, 3)};
    const Sprite4bpp sprite = {data, kIdentityMapping, 4, 1, 16};

    Harness h;
    h.renderer->drawSprite(sprite, 0, 0, false);

    assertCounts(PixelSource::Sprite4bpp, 4, 3);
}

/**
 * @brief A row span narrows what is decoded, not just what is written.
 *
 * Span tables are the existing mechanism for leading/trailing transparency;
 * the counter must reflect them, otherwise a P6 measurement would attribute
 * their savings to the clamp.
 */
void test_row_span_narrows_decoded_pixels(void) {
    const uint8_t data[] = {nibblePair(1, 0), nibblePair(2, 3)};
    const uint8_t rowMin[] = {1};
    const uint8_t rowMax[] = {3};
    const Sprite4bpp sprite = {data, kIdentityMapping, 4, 1, 16, rowMin, rowMax};

    Harness h;
    h.renderer->drawSprite(sprite, 0, 0, false);

    // Columns 1..2 examined; col 1 is transparent, col 2 is written.
    assertCounts(PixelSource::Sprite4bpp, 2, 1);
}

/**
 * @brief Tilemap tiles are attributed to Tilemap, never to the sprite families.
 *
 * The tilemap loops call the same inner blit as a standalone sprite. Without
 * the source parameter the two would be indistinguishable in a measured frame,
 * which is precisely the split P6 needs (tiles cross the edge every frame).
 */
void test_tilemap_is_attributed_to_tilemap(void) {
    uint8_t tileData[8 * 8 / 2];
    std::memset(tileData, 0x11, sizeof(tileData));  // every pixel index 1

    const Sprite4bpp tiles[2] = {
        {tileData, kIdentityMapping, 8, 8, 16},
        {tileData, kIdentityMapping, 8, 8, 16},
    };
    uint8_t indices[2] = {1, 1};

    TileMap4bpp map{};
    map.indices = indices;
    map.width = 2;
    map.height = 1;
    map.tiles = tiles;
    map.tileWidth = 8;
    map.tileHeight = 8;
    map.tileCount = 2;

    Harness h;
    h.renderer->drawTileMap(map, 0, 0, LayerType::Dynamic);

    assertCounts(PixelSource::Tilemap, 2 * 8 * 8, 2 * 8 * 8);
    assertCounts(PixelSource::Sprite4bpp, 0, 0);
}

/// reset() zeroes every family; getTotal() sums the survivors.
void test_reset_and_total(void) {
    const uint16_t oneBppData[] = {0b1111u};
    const Sprite oneBpp = {oneBppData, 4, 1};
    const uint8_t fourBppData[] = {nibblePair(1, 1)};
    const Sprite4bpp fourBpp = {fourBppData, kIdentityMapping, 2, 1, 16};

    Harness h;
    h.renderer->drawSprite(oneBpp, 0, 0, Color::White, false);
    h.renderer->drawSprite(fourBpp, 0, 1, false);

    PixelCounts total = getTotalPixelCounts();
    TEST_ASSERT_EQUAL_UINT32(4 + 2, total.decoded);
    TEST_ASSERT_EQUAL_UINT32(4 + 2, total.written);

    resetPixelCounts();
    total = getTotalPixelCounts();
    TEST_ASSERT_EQUAL_UINT32(0, total.decoded);
    TEST_ASSERT_EQUAL_UINT32(0, total.written);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();

    RUN_TEST(test_1bpp_fully_on_screen_counts_bbox_and_set_bits);
    RUN_TEST(test_1bpp_clipped_columns_are_decoded_not_written);
    RUN_TEST(test_2bpp_counts_transparent_pixels_as_decoded);
    RUN_TEST(test_4bpp_counts_transparent_pixels_as_decoded);
    RUN_TEST(test_row_span_narrows_decoded_pixels);
    RUN_TEST(test_tilemap_is_attributed_to_tilemap);
    RUN_TEST(test_reset_and_total);

    return UNITY_END();
}
