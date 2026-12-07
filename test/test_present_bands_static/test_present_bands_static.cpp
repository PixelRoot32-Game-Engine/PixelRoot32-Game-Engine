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
#include "graphics/StaticLayerSnapshot.h"
#include "graphics/StaticTilemapLayerCache.h"
#include "core/Engine.h"
#include "core/Scene.h"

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

/*
 * The scene-re-entry case, driven through Engine so it exercises the engine's
 * own beginFrame/present ordering rather than a hand-rolled frame.
 *
 * The bug this suite pins (S1): a game restores a WARM StaticLayerSnapshot on a
 * frame that is not a continuation of the previous one (scene re-entry / full
 * redraw). `beginFrame()` took a selective path because the previous frame —
 * belonging to the PREVIOUS scene — left dirty marks, so `restore()` repainted
 * only those cells and `presentPartial()` banded only those rows. The new
 * scene's static layer never reached the panel: the user kept seeing the old
 * scene outside a couple of rows. A scene switch must force a full redraw so
 * the warm snapshot is copied over the whole buffer and presented whole, while
 * steady-state frames must keep banding.
 */
namespace {

namespace core = pixelroot32::core;

constexpr uint8_t kStaticAFill = 0x11;  ///< Scene A's static layer byte.

/// Exposes the protected Engine::draw() to the frame driver below.
class TestEngine : public core::Engine {
public:
    using core::Engine::Engine;
    void drawFrame() { draw(); }
};

/// Engine + the panel-modelling surface, wired the way a game would build them.
struct EngineHarness {
    PanelSurface* surface = nullptr;
    std::unique_ptr<TestEngine> engine;
};

void buildEngine(EngineHarness& h) {
    auto surface = std::make_unique<PanelSurface>();
    h.surface = surface.get();
    surface->setSpriteBuffer(gFrameBuffer, sizeof(gFrameBuffer));

    DisplayConfig config = PIXELROOT32_CUSTOM_DISPLAY(surface.release(), kW, kH);
    h.engine = std::make_unique<TestEngine>(std::move(config));
    h.engine->init();
}

/// Mirrors Engine::run(): draw, then the banded present with its full fallback.
void drawAndPresent(EngineHarness& h) {
    h.engine->drawFrame();
    if (!h.engine->getRenderer().presentPartial()) {
        h.surface->present();
    }
}

int differingPixelsOn(const PanelSurface& surface) {
    int differing = 0;
    for (size_t i = 0; i < surface.panel.size(); ++i) {
        if (surface.panel[i] != gFrameBuffer[i]) {
            ++differing;
        }
    }
    return differing;
}

void assertSurfaceMatchesFrame(const PanelSurface& surface, const char* frame) {
    const int differing = differingPixelsOn(surface);
    if (differing != 0) {
        TEST_FAIL_MESSAGE(frame);
    }
    TEST_ASSERT_EQUAL_INT(0, differing);
}

/// Writes a whole-screen static layer straight into the framebuffer, the way a
/// `LayerType::Static` layer covers its cells without marking the dirty grid.
void paintFullStatic(Renderer& renderer, uint8_t fillByte) {
    uint8_t* fb = renderer.getDrawSurface().getSpriteBuffer();
    std::memset(fb, fillByte, static_cast<size_t>(kW) * kH);
}

/// A scene that caches its self-drawn static layer in a StaticLayerSnapshot.
class SnapshotScene : public core::Scene {
public:
    StaticLayerSnapshot snapshot;
    uint8_t fill = kStaticAFill;
    int moverX = 8;
    int moverY = 8;

    [[nodiscard]] bool allocate(Renderer& renderer) {
        return snapshot.allocateForRenderer(renderer);
    }

    void adviseFramebufferBeforeBeginFrame(Renderer& renderer) override {
        snapshot.adviseFramebufferBeforeBeginFrame(renderer);
    }

    void draw(Renderer& renderer) override {
        if (!snapshot.restore(renderer)) {
            paintFullStatic(renderer, fill);
            snapshot.capture(renderer);
        }
        renderer.drawFilledRectangle(moverX, moverY, kMoverSide, kMoverSide, Color::White);
    }
};

/// A different scene: a full-screen Static tilemap (no dirty marks) plus a mover.
/// The static layer sets `staticLayerDrawnThisFrame_`, so its own frames present
/// whole; what matters here is that it leaves only the mover's cell marked, so
/// the following scene re-entry starts from a selective-clear frame — the state
/// that used to leave the re-entered scene's static layer off the panel.
class TileScene : public core::Scene {
public:
    TileMap4bpp map = {};
    int moverX = 8;
    int moverY = 40;

    void draw(Renderer& renderer) override {
        renderer.drawTileMap(map, 0, 0, LayerType::Static);
        renderer.drawFilledRectangle(moverX, moverY, kMoverSide, kMoverSide, Color::White);
    }
};

/// Exposes SceneManager push/pop so the stack cases can be driven like Engine's
/// own scene-stack changes (both must force a full redraw, exactly like a swap).
class StackEngine : public core::Engine {
public:
    using core::Engine::Engine;
    void drawFrame() { draw(); }
    void push(core::Scene* scene) { sceneManager.pushScene(scene); }
    void pop() { sceneManager.popScene(); }
};

/// A scene with no static layer and no snapshot: only a single mover is drawn,
/// leaving the rest of the framebuffer untouched. A scene switch into it still
/// must not band, because the frame is not a continuation of the previous one.
class SparseScene : public core::Scene {
public:
    void draw(Renderer& renderer) override {
        renderer.drawFilledRectangle(8, 8, kMoverSide, kMoverSide, Color::White);
    }
};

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

/**
 * S1: re-entering a scene with a warm StaticLayerSnapshot must present the
 * restored static layer. The frame is not a continuation of the previous one —
 * the previous frame was the previous scene — so a selective restore plus bands
 * would leave the new static layer off the panel.
 */
void test_present_bands_snapshot_reentry_presents_restored_static(void) {
    EngineHarness h;
    buildEngine(h);

    SnapshotScene sceneA;
    TileScene sceneB;
    sceneB.map = mapOver(gIndicesB);
    TEST_ASSERT_TRUE(sceneA.allocate(h.engine->getRenderer()));

    // 1. Enter A cold: the snapshot is empty, so A paints its static layer and
    //    captures it. Nothing was marked last frame, so this presents whole.
    h.engine->setScene(&sceneA);
    drawAndPresent(h);
    TEST_ASSERT_EQUAL_INT(1, h.surface->fullPresents);
    TEST_ASSERT_EQUAL_INT(0, h.surface->bandPresents);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(kStaticAFill, h.surface->panel[0],
                                    "cold scene A should show its static layer");
    assertSurfaceMatchesFrame(*h.surface, "cold scene A frame diverged");

    // 2. A steady frame: the snapshot is warm and only the mover moves. This is
    //    exactly what the banded present exists for, and it must keep banding.
    sceneA.moverX = 24;
    const int fullBeforeSteady = h.surface->fullPresents;
    const int bandBeforeSteady = h.surface->bandPresents;
    drawAndPresent(h);
    TEST_ASSERT_EQUAL_INT_MESSAGE(bandBeforeSteady + 1, h.surface->bandPresents,
                                  "a warm snapshot frame that only moves a dynamic actor must still band");
    TEST_ASSERT_EQUAL_INT(fullBeforeSteady, h.surface->fullPresents);
    assertSurfaceMatchesFrame(*h.surface, "warm scene A frame diverged");

    // 3. Enter B. Its full-screen Static tilemap paints elsewhere; the mover is
    //    the only thing marked.
    h.engine->setScene(&sceneB);
    drawAndPresent(h);
    assertSurfaceMatchesFrame(*h.surface, "scene B entry frame diverged");
    TEST_ASSERT_TRUE_MESSAGE(h.surface->panel[0] != kStaticAFill,
                             "scene B must paint different pixels from scene A for this test to mean anything");

    const int fullBeforeReentry = h.surface->fullPresents;
    const int bandBeforeReentry = h.surface->bandPresents;

    // 4. Re-enter A with the snapshot still warm. The frame is not a
    //    continuation of scene B, so the whole restored static layer must reach
    //    the panel: no bands, one full present, and A's pixels everywhere A
    //    expects them.
    sceneA.moverX = 40;
    sceneA.moverY = 8;
    h.engine->setScene(&sceneA);
    drawAndPresent(h);

    TEST_ASSERT_EQUAL_INT_MESSAGE(bandBeforeReentry, h.surface->bandPresents,
                                  "re-entering a scene must not present the restored static layer in bands");
    TEST_ASSERT_EQUAL_INT_MESSAGE(fullBeforeReentry + 1, h.surface->fullPresents,
                                  "the first frame after a scene switch must present the whole frame");
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(kStaticAFill, h.surface->panel[0],
                                    "the restored static layer must reach the panel on scene re-entry");
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(kStaticAFill, gFrameBuffer[0],
                                    "the restored static layer must cover the framebuffer on scene re-entry");
    assertSurfaceMatchesFrame(*h.surface, "scene re-entry frame diverged");
}

/**
 * PRESERVE: a warm snapshot steady state must still present in bands. Without
 * this the S1 fix could pass by disabling the banded present on every frame, so
 * the scene-re-entry assertion above has to be paired with this control.
 */
void test_present_bands_snapshot_steady_state_still_bands(void) {
    EngineHarness h;
    buildEngine(h);

    SnapshotScene sceneA;
    TEST_ASSERT_TRUE(sceneA.allocate(h.engine->getRenderer()));

    h.engine->setScene(&sceneA);
    drawAndPresent(h);  // cold: full present
    TEST_ASSERT_EQUAL_INT(1, h.surface->fullPresents);
    TEST_ASSERT_EQUAL_INT(0, h.surface->bandPresents);

    // Warm snapshot, mover moves one cell: this is the steady state the bands
    // are for, and a scene switch is not involved.
    sceneA.moverX = 24;
    drawAndPresent(h);
    assertSurfaceMatchesFrame(*h.surface, "warm snapshot frame diverged");
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, h.surface->bandPresents,
                                  "a warm snapshot steady frame must still present in bands");
    TEST_ASSERT_EQUAL_INT(1, h.surface->fullPresents);
}

/**
 * The full redraw forced on a scene-switch frame must not leak into the next
 * frame: once the generation is stable again, a warm snapshot steady frame must
 * return to banding. Without this, "force a full redraw on scene change" could
 * silently degrade into "always full present" and still pass the re-entry test.
 */
void test_present_bands_steady_frame_after_scene_switch_still_bands(void) {
    EngineHarness h;
    buildEngine(h);
    SnapshotScene sceneA;
    TileScene sceneB;
    sceneB.map = mapOver(gIndicesB);
    TEST_ASSERT_TRUE(sceneA.allocate(h.engine->getRenderer()));
    h.engine->setScene(&sceneA);
    drawAndPresent(h);  // cold: full
    sceneA.moverX = 24;
    drawAndPresent(h);  // steady: band
    h.engine->setScene(&sceneB);
    drawAndPresent(h);  // full
    h.engine->setScene(&sceneA);
    drawAndPresent(h);  // re-entry: full

    const int fullBefore = h.surface->fullPresents;
    const int bandBefore = h.surface->bandPresents;
    sceneA.moverX = 32;
    drawAndPresent(h);
    TEST_ASSERT_EQUAL_INT_MESSAGE(bandBefore + 1, h.surface->bandPresents,
                                  "the steady frame after a switch frame must band");
    TEST_ASSERT_EQUAL_INT(fullBefore, h.surface->fullPresents);
    assertSurfaceMatchesFrame(*h.surface, "post-switch steady frame diverged");
}

/**
 * popScene() back onto a scene with a warm snapshot: the frame is not a
 * continuation of the overlay's frame, so the restored base layer must be
 * presented whole, not banded.
 */
void test_present_bands_pop_back_to_warm_snapshot_presents_whole(void) {
    auto surface = std::make_unique<PanelSurface>();
    PanelSurface* sf = surface.get();
    sf->setSpriteBuffer(gFrameBuffer, sizeof(gFrameBuffer));
    DisplayConfig config = PIXELROOT32_CUSTOM_DISPLAY(surface.release(), kW, kH);
    StackEngine engine(std::move(config));
    engine.init();

    SnapshotScene base;
    SnapshotScene overlay;
    TEST_ASSERT_TRUE(base.allocate(engine.getRenderer()));
    TEST_ASSERT_TRUE(overlay.allocate(engine.getRenderer()));

    auto frame = [&]() {
        engine.drawFrame();
        if (!engine.getRenderer().presentPartial()) {
            sf->present();
        }
    };

    engine.setScene(&base);
    frame();
    base.moverX = 24;
    frame();

    overlay.fill = 0x22;
    engine.push(&overlay);
    frame();

    const int fullBeforePop = static_cast<int>(sf->fullPresents);
    engine.pop();
    frame();
    TEST_ASSERT_EQUAL_INT_MESSAGE(fullBeforePop + 1, sf->fullPresents,
                                  "the frame after popScene must present whole");
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(kStaticAFill, sf->panel[0],
                                    "restored base layer must reach the panel after popScene");
    int differing = 0;
    for (size_t i = 0; i < sf->panel.size(); ++i) {
        if (sf->panel[i] != gFrameBuffer[i]) {
            ++differing;
        }
    }
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, differing, "post-pop frame diverged");
}

/**
 * A scene switch without any snapshot must still present whole. It exercises the
 * generation check on its own, independent of StaticLayerSnapshot: the previous
 * scene's marks are all the selective path would have to work from, and they do
 * not describe the new scene. (MockDrawSurface::clearBuffer does not zero the
 * sprite, so this asserts the present path, not blank pixels.)
 */
void test_present_bands_switch_without_snapshot_presents_whole(void) {
    EngineHarness h;
    buildEngine(h);
    TileScene sceneB;
    sceneB.map = mapOver(gIndicesB);
    SparseScene sparse;

    h.engine->setScene(&sceneB);
    drawAndPresent(h);
    const int fullBefore = h.surface->fullPresents;
    const int bandBefore = h.surface->bandPresents;

    h.engine->setScene(&sparse);
    drawAndPresent(h);
    TEST_ASSERT_EQUAL_INT_MESSAGE(fullBefore + 1, h.surface->fullPresents,
                                  "a scene switch must present the whole frame even without a snapshot");
    TEST_ASSERT_EQUAL_INT(bandBefore, h.surface->bandPresents);
    assertSurfaceMatchesFrame(*h.surface, "sparse switch frame diverged");
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_present_bands_static_cache_rebuild_presents_rewritten_rows);
    RUN_TEST(test_present_bands_plain_static_layer_presents_rewritten_rows);
    RUN_TEST(test_present_bands_still_band_a_dynamic_only_frame);
    RUN_TEST(test_present_bands_snapshot_reentry_presents_restored_static);
    RUN_TEST(test_present_bands_snapshot_steady_state_still_bands);
    RUN_TEST(test_present_bands_steady_frame_after_scene_switch_still_bands);
    RUN_TEST(test_present_bands_pop_back_to_warm_snapshot_presents_whole);
    RUN_TEST(test_present_bands_switch_without_snapshot_presents_whole);
    return UNITY_END();
}
