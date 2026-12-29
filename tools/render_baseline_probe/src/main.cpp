/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */

/**
 * @file main.cpp
 * @brief Baseline probe for the 2D render path (the P1-vs-P4 decision).
 *
 * Runs four fixed scenes on a real panel and prints one CSV row per second
 * with the three numbers the optimisation plan is waiting on:
 *
 * - bus time, split into the driver's own stages (`b*` columns, `bbytes`);
 * - `dirty`, the fraction of the 8x8 dirty grid the previous frame touched;
 * - the frame split between `upd`, `draw`, the clear inside `draw` and `pres`.
 *
 * Output goes through the engine's logger (`core/Log.h`), never a raw Serial
 * call: the logger is the project's single output path and it is what works on
 * both the ESP32 and native builds. Rows are printed at LogLevel::Profiling, so
 * they carry a `[PROFILING] ` prefix and the envs enable
 * PIXELROOT32_DEBUG_MODE - without it log() is a compile-time no-op. The logger
 * formats into a 256 byte buffer, so the row is kept under it: a longer row is
 * truncated silently, which is why the column names are abbreviated.
 *
 * It measures; it does not judge. See README.md for the four scenes, the column
 * meanings and the arithmetic that turns the rows into a P1/P4 decision.
 *
 * Everything here is a consumer of the engine: it adds no rendering path of its
 * own, so the numbers describe the code that ships.
 */

#include <Arduino.h>

#include "core/Engine.h"
#include "core/Log.h"
#include "core/RenderTelemetry.h"
#include "core/Scene.h"
#include "graphics/Renderer.h"
#include "graphics/StaticLayerSnapshot.h"
#include "graphics/StaticTilemapLayerCache.h"
#include "input/InputConfig.h"

/// Seconds each scene runs before the probe advances to the next one.
#ifndef RUN_MODE_SECONDS
#define RUN_MODE_SECONDS 15
#endif

/// Rows are suppressed this long after a scene change (cache and grid warm-up).
#ifndef RUN_WARMUP_MS
#define RUN_WARMUP_MS 2000
#endif

namespace pr32 = pixelroot32;
namespace gfx = pr32::graphics;
namespace telemetry = pr32::core::telemetry;
namespace logging = pr32::core::logging;

namespace {

using gfx::Color;
using gfx::Sprite;
using gfx::Sprite4bpp;
using gfx::TileMap;
using gfx::TileMap4bpp;

// ---------------------------------------------------------------------------
// Board
// ---------------------------------------------------------------------------

/**
 * @brief Buttons, per board.
 *
 * The probe does not read them (the scenes advance on a timer), but the engine
 * needs an InputConfig. They still have to avoid the panel's pins: the classic
 * board's map puts the right button on 14, which is that panel's SCLK, and
 * re-driving that pin as an input after the display took it stops the SPI clock
 * and hangs the first present(). The S3 has fewer pins to spare - 19/20 are its
 * native USB, 26-32 its flash - so it gets its own set.
 */
#if defined(CONFIG_IDF_TARGET_ESP32S3)
constexpr int kBtnUp = 4;
constexpr int kBtnDown = 5;
constexpr int kBtnLeft = 6;
constexpr int kBtnRight = 7;
constexpr int kBtnA = 15;
constexpr int kBtnB = 16;
#else
constexpr int kBtnUp = 32;
constexpr int kBtnDown = 33;
constexpr int kBtnLeft = 25;
constexpr int kBtnRight = 26;
constexpr int kBtnA = 27;
constexpr int kBtnB = 13;
#endif

/// @brief The panel each env compiles TFT_eSPI for.
#if defined(CONFIG_IDF_TARGET_ESP32S3)
constexpr gfx::DisplayType kPanelType = gfx::DisplayType::ST7735;
#else
constexpr gfx::DisplayType kPanelType = gfx::DisplayType::ILI9341_2;
#endif

// ---------------------------------------------------------------------------
// Scenes
// ---------------------------------------------------------------------------

/**
 * @enum BenchMode
 * @brief The four scenes the analysis document asks to measure.
 */
enum class BenchMode : uint8_t {
    Still = 0,   ///< Fixed camera, tilemap background, three moving sprites.
    Scroll,      ///< Same world, camera pans every frame (whole framebuffer changes).
    Iso,         ///< 15x15 isometric room drawn sprite-per-cell, camera locked.
    StaticRebuild, ///< StaticTilemapLayerCache rebuilt every frame (camera pans).
    Count
};

const char* modeName(BenchMode mode) {
    switch (mode) {
        case BenchMode::Still:         return "still";
        case BenchMode::Scroll:        return "scroll";
        case BenchMode::Iso:           return "iso";
        case BenchMode::StaticRebuild: return "static_rebuild";
        case BenchMode::Count:
        default:                       return "?";
    }
}

// ---------------------------------------------------------------------------
// 1bpp world: 16 px tiles, 30x15 cells (480x240), scrollable horizontally
// ---------------------------------------------------------------------------
constexpr int kTile = 16;
constexpr int kMapW = 30;
constexpr int kMapH = 15;

constexpr uint16_t kTileEmpty[kTile] = {
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
};

constexpr uint16_t kTileGround[kTile] = {
    0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
    0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF
};

constexpr uint16_t kTileBrick[kTile] = {
    0xF0F0, 0xF0F0, 0x0F0F, 0x0F0F, 0xF0F0, 0xF0F0, 0x0F0F, 0x0F0F,
    0xF0F0, 0xF0F0, 0x0F0F, 0x0F0F, 0xF0F0, 0xF0F0, 0x0F0F, 0x0F0F
};

constexpr uint16_t kTilePlatform[kTile] = {
    0x0000, 0x0000, 0x0000, 0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
    0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000
};

constexpr uint16_t kHeroBits[kTile] = {
    0x0180, 0x03C0, 0x07E0, 0x0FF0, 0x1FF8, 0x3FFC, 0x7FFE, 0xFFFF,
    0xFFFF, 0x7FFE, 0x3FFC, 0x1FF8, 0x0FF0, 0x07E0, 0x03C0, 0x0180
};

const Sprite kTiles[4] = {
    {kTileEmpty,    kTile, kTile},
    {kTileGround,   kTile, kTile},
    {kTileBrick,    kTile, kTile},
    {kTilePlatform, kTile, kTile}
};

const Sprite kHero = {kHeroBits, kTile, kTile};

uint8_t gIndices[kMapW * kMapH];

TileMap gMap = {
    gIndices,
    static_cast<uint8_t>(kMapW),
    static_cast<uint8_t>(kMapH),
    kTiles,
    static_cast<uint8_t>(kTile),
    static_cast<uint8_t>(kTile),
    static_cast<uint16_t>(sizeof(kTiles) / sizeof(kTiles[0]))
};

void buildWorld(BenchMode mode) {
    const int total = kMapW * kMapH;
    for (int i = 0; i < total; ++i) {
        gIndices[i] = 0;
    }

    // The scroll scene is the control case for "everything changed", and it only
    // is one if every cell is painted: the renderer marks the cells it paints,
    // so a map that is four fifths empty sky reports a dirty ratio of ~0.2 no
    // matter how far the camera moves - the empty tiles are neither drawn nor
    // marked. Measured on hardware, that turned the control into a copy of the
    // still scene. Hence a fully opaque checkerboard for this mode only.
    if (mode == BenchMode::Scroll) {
        for (int y = 0; y < kMapH; ++y) {
            for (int x = 0; x < kMapW; ++x) {
                gIndices[y * kMapW + x] = (((x + y) & 1) != 0) ? 2 : 1;
            }
        }
        return;
    }

    // Two rows of ground, then a brick band and three floating platforms. The
    // layout does not matter for timing; what matters is that most cells are
    // painted (opaque) and that the pattern repeats without huge empty runs.
    for (int x = 0; x < kMapW; ++x) {
        gIndices[(kMapH - 1) * kMapW + x] = 1;
        gIndices[(kMapH - 2) * kMapW + x] = 1;
        if ((x % 7) < 3) {
            gIndices[(kMapH - 4) * kMapW + x] = 2;
        }
    }
    for (int x = 4; x < 11; ++x) {
        gIndices[(kMapH - 7) * kMapW + x] = 3;
    }
    for (int x = 16; x < 24; ++x) {
        gIndices[(kMapH - 9) * kMapW + x] = 3;
    }
    for (int x = 24; x < 29; ++x) {
        gIndices[(kMapH - 6) * kMapW + x] = 3;
    }
}

// ---------------------------------------------------------------------------
// 4bpp static-rebuild world: same 30x15 grid of 16 px tiles as the 1bpp world,
// fully opaque, drawn through StaticTilemapLayerCache with a moving camera.
// ---------------------------------------------------------------------------
constexpr int kRebuildSpriteBytes = (kTile * kTile) / 2;

uint8_t gRebuildTileA[kRebuildSpriteBytes];
uint8_t gRebuildTileB[kRebuildSpriteBytes];
uint8_t gRebuildIndices[kMapW * kMapH];

const Color kRebuildPalette[4] = {
    Color::Transparent, Color::Purple, Color::DarkGreen, Color::LightGreen
};

Sprite4bpp gRebuildTiles[3] = {
    { gRebuildTileA, kRebuildPalette, kTile, kTile, 4 },
    { gRebuildTileA, kRebuildPalette, kTile, kTile, 4 },
    { gRebuildTileB, kRebuildPalette, kTile, kTile, 4 }
};

TileMap4bpp gRebuildMap = {
    gRebuildIndices,
    static_cast<uint16_t>(kMapW),
    static_cast<uint16_t>(kMapH),
    gRebuildTiles,
    static_cast<uint8_t>(kTile),
    static_cast<uint8_t>(kTile),
    static_cast<uint16_t>(sizeof(gRebuildTiles) / sizeof(gRebuildTiles[0]))
};

// ---------------------------------------------------------------------------
// 4bpp isometric room: generated so the probe carries no binary assets
// ---------------------------------------------------------------------------
constexpr int kIsoCells = 15;         ///< 15x15 cells: 225 drawSprite calls per frame.
constexpr int kIsoOriginX = 120;
constexpr int kIsoOriginY = 44;

/// Sprite edge in px, i.e. the step between two cells on either axis.
constexpr int kIsoStepPx = 8;

constexpr int kSpriteBytes = (kTile * kTile) / 2;

uint8_t gIsoTilePixels[kSpriteBytes];
uint8_t gBallPixels[kSpriteBytes];

const Color kIsoPalette[4] = {
    Color::Transparent, Color::Purple, Color::DarkGreen, Color::LightGreen
};
const Color kBallPalette[4] = {
    Color::Transparent, Color::Red, Color::Gold, Color::White
};

Sprite4bpp gIsoTile = {gIsoTilePixels, kIsoPalette, kTile, kTile, 4};
Sprite4bpp gBall = {gBallPixels, kBallPalette, kTile, kTile, 4};

/// @brief Writes one 4bpp pixel. Nibble order follows the sprite format.
void putPixel(uint8_t* buffer, int width, int x, int y, uint8_t index) {
    uint8_t& byte = buffer[(y * width + x) >> 1];
    if ((x & 1) != 0) {
        byte = static_cast<uint8_t>((byte & 0xF0) | (index & 0x0F));
    } else {
        byte = static_cast<uint8_t>((byte & 0x0F) | ((index & 0x0F) << 4));
    }
}

/// @brief Fills the opaque 4bpp rebuild tiles after putPixel() is defined.
///
/// Tile A is a solid index-2 fill and tile B a 4x4 checker of indices 1 and 3,
/// so a moving camera changes visible pixels as well as cell boundaries.
void buildRebuildTiles() {
    for (int i = 0; i < kRebuildSpriteBytes; ++i) {
        gRebuildTileA[i] = 0;
        gRebuildTileB[i] = 0;
    }
    for (int y = 0; y < kTile; ++y) {
        for (int x = 0; x < kTile; ++x) {
            putPixel(gRebuildTileA, kTile, x, y, 2);
            const uint8_t index = ((((x / 4) + (y / 4)) & 1) != 0) ? 3 : 1;
            putPixel(gRebuildTileB, kTile, x, y, index);
        }
    }
    for (int y = 0; y < kMapH; ++y) {
        for (int x = 0; x < kMapW; ++x) {
            gRebuildIndices[y * kMapW + x] = (((x + y) & 1) != 0) ? 2 : 1;
        }
    }
}

/**
 * @brief A 16x16 diamond tile: 8 opaque rows, the rest transparent.
 *
 * Half-empty rows are deliberate. A blitter that walks the row span skips the
 * transparent tail; one that walks the bounding box does not. Either way the
 * frame is drawn, so the probe measures whichever path the engine takes.
 */
void buildIsoTile() {
    for (int i = 0; i < kSpriteBytes; ++i) {
        gIsoTilePixels[i] = 0;
    }
    for (int y = 0; y < 8; ++y) {
        int halfWidth = 8 - ((y < 4) ? (2 * (3 - y)) : (2 * (y - 4)));
        if (halfWidth <= 0) {
            continue;
        }
        for (int x = 8 - halfWidth; x < 8 + halfWidth; ++x) {
            putPixel(gIsoTilePixels, kTile, x, y, 2);
        }
    }
}

/// @brief An 8x8 opaque ball centred in a 16x16 sprite.
void buildBall() {
    for (int i = 0; i < kSpriteBytes; ++i) {
        gBallPixels[i] = 0;
    }
    for (int y = 4; y < 12; ++y) {
        for (int x = 4; x < 12; ++x) {
            putPixel(gBallPixels, kTile, x, y, 1);
        }
    }
}

/// @brief Integer triangle wave, so the animation needs no float and no RNG.
int triangle(int tick, int period, int amplitude) {
    if (period <= 0) {
        return 0;
    }
    const int phase = tick % period;
    const int half = period / 2;
    if (half <= 0) {
        return 0;
    }
    return (phase < half) ? (phase * amplitude) / half
                          : ((period - phase) * amplitude) / half;
}

// ---------------------------------------------------------------------------
// Reporting
// ---------------------------------------------------------------------------

BenchMode gMode = BenchMode::Still;
uint32_t gModeStartMs = 0;
uint32_t gSceneFrames = 0;
uint32_t gSceneBandedFrames = 0;
uint32_t gSceneFullFrames = 0;

struct WindowAccumulator {
    uint32_t frames = 0;
    uint32_t updateUs = 0;
    uint32_t eventsUs = 0;
    uint32_t drawUs = 0;
    uint32_t clearUs = 0;
    uint32_t presentUs = 0;
    uint32_t busSetupUs = 0;
    uint32_t busScaleUs = 0;
    uint32_t busPushUs = 0;
    uint32_t busWaitUs = 0;
    uint32_t busEndUs = 0;
    uint32_t busTotalUs = 0;
    uint32_t busBytes = 0;
    uint32_t dirtyMarked = 0;
    uint32_t dirtyTotal = 0;
    uint32_t bandedFrames = 0;
    uint32_t fullFrames = 0;
};

WindowAccumulator gWindow;
uint32_t gWindowStartMs = 0;

void restartWindow(uint32_t now) {
    gWindow = WindowAccumulator{};
    gWindowStartMs = now;
}

uint32_t averageOf(uint32_t sum, uint32_t frames) {
    return frames == 0 ? 0u : sum / frames;
}

/**
 * @brief Telemetry sink: accumulates frames and prints one CSV row per second.
 *
 * Printing here costs roughly 10 ms of UART at 115200 for a row of this width.
 * It inflates the single frame it lands in, which is why the row is an average
 * over the whole window instead of a per-frame dump. Longer rows do not help:
 * four extra fields buy one extra percent of window noise.
 */
void onFrame(const telemetry::FrameTelemetry& frame) {
    if (!frame.redrew) {
        return;
    }

    const uint32_t now = millis();
    if ((now - gModeStartMs) < static_cast<uint32_t>(RUN_WARMUP_MS)) {
        return;
    }

    ++gWindow.frames;
    gWindow.updateUs += frame.updateUs;
    gWindow.eventsUs += frame.eventsUs;
    gWindow.drawUs += frame.drawUs;
    gWindow.clearUs += frame.clearUs;
    gWindow.presentUs += frame.presentUs;
    gWindow.busSetupUs += frame.busSetupUs;
    gWindow.busScaleUs += frame.busScaleUs;
    gWindow.busPushUs += frame.busPushUs;
    gWindow.busWaitUs += frame.busWaitUs;
    gWindow.busEndUs += frame.busEndUs;
    gWindow.busTotalUs += frame.busTotalUs;
    gWindow.busBytes += frame.busBytes;
    gWindow.dirtyMarked += frame.dirtyMarkedCells;
    gWindow.dirtyTotal += frame.dirtyTotalCells;
    if (frame.presentedBanded) {
        ++gWindow.bandedFrames;
        ++gSceneBandedFrames;
    } else {
        ++gWindow.fullFrames;
        ++gSceneFullFrames;
    }

    const uint32_t elapsedMs = now - gWindowStartMs;
    if (elapsedMs < 1000u) {
        return;
    }

    const uint32_t frames = gWindow.frames;
    if (frames == 0) {
        restartWindow(now);
        return;
    }

    const float fps = (static_cast<float>(frames) * 1000.0f) /
                      static_cast<float>(elapsedMs);
    // The dirty ratio is averaged over cells, not over frames: a frame with a
    // full grid counts more than one with half of it, which is what the clear
    // actually cost on average.
    const float dirtyRatio = (gWindow.dirtyTotal == 0)
        ? 0.0f
        : static_cast<float>(gWindow.dirtyMarked) /
          static_cast<float>(gWindow.dirtyTotal);

    const uint32_t drawWorkUs = averageOf(gWindow.drawUs, frames) -
                                averageOf(gWindow.clearUs, frames);

    logging::log(
        logging::LogLevel::Profiling,
        "scene=%s frames=%u fps=%.1f upd=%u evt=%u draw=%u "
        "clr=%u dwork=%u pres=%u btot=%u bsetup=%u "
        "bscale=%u bpush=%u bwait=%u bend=%u bbytes=%u "
        "dirty=%.3f dm=%u dc=%u band=%u full=%u sfr=%u",
        modeName(gMode),
        static_cast<unsigned>(frames),
        fps,
        static_cast<unsigned>(averageOf(gWindow.updateUs, frames)),
        static_cast<unsigned>(averageOf(gWindow.eventsUs, frames)),
        static_cast<unsigned>(averageOf(gWindow.drawUs, frames)),
        static_cast<unsigned>(averageOf(gWindow.clearUs, frames)),
        static_cast<unsigned>(drawWorkUs),
        static_cast<unsigned>(averageOf(gWindow.presentUs, frames)),
        static_cast<unsigned>(averageOf(gWindow.busTotalUs, frames)),
        static_cast<unsigned>(averageOf(gWindow.busSetupUs, frames)),
        static_cast<unsigned>(averageOf(gWindow.busScaleUs, frames)),
        static_cast<unsigned>(averageOf(gWindow.busPushUs, frames)),
        static_cast<unsigned>(averageOf(gWindow.busWaitUs, frames)),
        static_cast<unsigned>(averageOf(gWindow.busEndUs, frames)),
        static_cast<unsigned>(averageOf(gWindow.busBytes, frames)),
        dirtyRatio,
        static_cast<unsigned>(averageOf(gWindow.dirtyMarked, frames)),
        static_cast<unsigned>(averageOf(gWindow.dirtyTotal, frames)),
        static_cast<unsigned>(gWindow.bandedFrames),
        static_cast<unsigned>(gWindow.fullFrames),
        static_cast<unsigned>(gSceneFrames));

    restartWindow(now);
}

// ---------------------------------------------------------------------------
// Scene
// ---------------------------------------------------------------------------

/// The engine object is defined at the bottom of this translation unit; forward
/// declare it so BenchScene::init() can allocate the snapshot against the
/// renderer it owns. Both the declaration and the definition live in this
/// anonymous namespace, so they bind to the same internal-linkage object.
extern pr32::core::Engine gEngine;

#if PROBE_STATIC_SNAPSHOT
/// Framebuffer cache for the iso room (P4). Captured once after the room is
/// drawn, restored instead of the 225 per-cell drawSprite calls every later
/// frame. The moving ball is drawn after the restore/capture split, so it is
/// never part of the snapshot.
pixelroot32::graphics::StaticLayerSnapshot gIsoSnapshot;
#endif

/// Static 4bpp tilemap cache for the static_rebuild scene. Allocated once in
/// setup() before Engine::init(); the camera moves every frame, so each draw()
/// rebuilds it.
gfx::StaticTilemapLayerCache gRebuildCache;

class BenchScene : public pr32::core::Scene {
public:
    void init() override;
    void update(unsigned long deltaTime) override;
    void draw(gfx::Renderer& renderer) override;
    void adviseFramebufferBeforeBeginFrame(gfx::Renderer& renderer) override;

private:
    uint32_t tick_ = 0;

    void drawStill(gfx::Renderer& renderer);
    void drawScroll(gfx::Renderer& renderer);
    void drawIso(gfx::Renderer& renderer);
    void drawStaticRebuild(gfx::Renderer& renderer);
    void drawIsoRoom(gfx::Renderer& renderer);
    void drawIsoBall(gfx::Renderer& renderer);
};

void BenchScene::init() {
    pr32::core::Scene::init();
    gfx::setPalette(gfx::PaletteType::PR32);
    buildWorld(gMode);
    buildIsoTile();
    buildBall();
    buildRebuildTiles();
    tick_ = 0;
    gSceneFrames = 0;
    gSceneBandedFrames = 0;
    gSceneFullFrames = 0;
    gModeStartMs = millis();
    restartWindow(gModeStartMs);

#if PROBE_STATIC_SNAPSHOT
    // Allocate off the game loop (Scene::init contract). A failure is not fatal:
    // restore() keeps reporting cold, the probe redraws the room every frame and
    // the numbers simply show no P4 gain.
    if (!gIsoSnapshot.allocateForRenderer(gEngine.getRenderer())) {
        logging::log(logging::LogLevel::Error, "# snapshot allocate failed");
    }
#endif
}

void BenchScene::update(unsigned long deltaTime) {
    (void)deltaTime;

    const uint32_t now = millis();
    if (gModeStartMs == 0) {
        gModeStartMs = now;
        restartWindow(now);
    }

    if ((now - gModeStartMs) >= (static_cast<uint32_t>(RUN_MODE_SECONDS) * 1000u)) {
        logging::log(logging::LogLevel::Info,
                      "# scene=%s done banded=%u full=%u",
                      modeName(gMode),
                      static_cast<unsigned>(gSceneBandedFrames),
                      static_cast<unsigned>(gSceneFullFrames));
        const uint8_t next = (static_cast<uint8_t>(gMode) + 1u) %
                             static_cast<uint8_t>(BenchMode::Count);
        gMode = static_cast<BenchMode>(next);
        buildWorld(gMode);
        gRebuildCache.invalidate();
        // The room is rebuilt per entry, so a fresh capture on the next iso
        // frame is simpler (and correct) than reasoning about what changed.
#if PROBE_STATIC_SNAPSHOT
        // Redraw and re-capture the room on every entry. A wholesale snapshot
        // restore paints the framebuffer without marking the dirty rows, and
        // partial present would never send those rows; redrawing the room marks
        // them. The cold path captures right after the redraw, before the ball.
        gIsoSnapshot.invalidate();
        gEngine.getRenderer().forceFullRedraw();
#endif
        gModeStartMs = now;
        gSceneFrames = 0;
        gSceneBandedFrames = 0;
        gSceneFullFrames = 0;
        restartWindow(now);
        logging::log(logging::LogLevel::Info, "# scene=%s start t=%lums",
                      modeName(gMode), static_cast<unsigned long>(now));
    }

    ++gSceneFrames;

    if (gSceneFrames <= 3u) {
        logging::log(logging::LogLevel::Info, "# update %u",
                      static_cast<unsigned>(gSceneFrames));
    }

    // Liveness marker. A probe that hangs in present() looks exactly like a probe
    // that measures nothing, so the loop proves it is turning independently of
    // the telemetry sink. Roughly every four seconds at the panel's frame rate.
    if ((gSceneFrames % 150u) == 0u) {
        logging::log(logging::LogLevel::Info, "# alive scene=%s frames=%u",
                      modeName(gMode), static_cast<unsigned>(gSceneFrames));
    }
}

void BenchScene::draw(gfx::Renderer& renderer) {
    if (tick_ < 3u) {
        logging::log(logging::LogLevel::Info, "# draw begin %u",
                      static_cast<unsigned>(tick_));
    }
    switch (gMode) {
        case BenchMode::Still:         drawStill(renderer);         break;
        case BenchMode::Scroll:        drawScroll(renderer);        break;
        case BenchMode::Iso:           drawIso(renderer);           break;
        case BenchMode::StaticRebuild: drawStaticRebuild(renderer); break;
        case BenchMode::Count:         drawStill(renderer);         break;
    }
    ++tick_;
    if (tick_ <= 3u) {
        logging::log(logging::LogLevel::Info, "# draw end %u",
                      static_cast<unsigned>(tick_));
    }
}

/// Fixed camera: the tilemap never changes on screen, only three sprites move.
void BenchScene::drawStill(gfx::Renderer& renderer) {
    renderer.setDisplayOffset(0, 0);
    renderer.drawTileMap(gMap, 0, 0, Color::Brown);

    const int x0 = triangle(static_cast<int>(tick_), 240, 200) + 8;
    const int x1 = triangle(static_cast<int>(tick_) + 80, 240, 200) + 8;
    const int x2 = triangle(static_cast<int>(tick_) + 160, 240, 200) + 8;

    // Three rows far enough apart that their dirty cells never merge. The
    // reference canvas is 240 px tall; the S3's 128 px panel cannot hold the
    // third row at 152, so the same three rows are compressed into it - the
    // number of moving sprites, not their spacing, is what the scene measures.
    const bool tall = renderer.getLogicalHeight() >= 240;
    renderer.drawSprite(kHero, x0, tall ? 40 : 8, Color::White, false);
    renderer.drawSprite(kHero, x1, tall ? 96 : 48, Color::LightBlue, false);
    renderer.drawSprite(kHero, x2, tall ? 152 : 88, Color::Gold, false);
}

/// Same world, camera pans three pixels per frame: every pixel of the
/// framebuffer changes, so the dirty grid covers the screen and a partial
/// present has nothing left to save.
void BenchScene::drawScroll(gfx::Renderer& renderer) {
    // Renderer's logical size, not the LOGICAL_WIDTH macro: on a rotated panel
    // the macro holds the pre-swap value and the renderer holds the effective
    // one (320x240 for a 240x320 portrait panel at rotation 1).
    const int maxCamera = (kMapW * kTile) - renderer.getLogicalWidth();
    const int cameraX = (static_cast<int>(tick_) * 3) % (maxCamera > 0 ? maxCamera : 1);

    renderer.setDisplayOffset(-cameraX, 0);
    renderer.drawTileMap(gMap, 0, 0, Color::Brown);
    // The hero is drawn in world space, so it is the only element that holds
    // still relative to the camera - and it still moves in screen space.
    renderer.drawSprite(kHero, cameraX + 100, renderer.getLogicalHeight() / 2,
                        Color::White, false);
    renderer.setDisplayOffset(0, 0);
}

/// @brief Camera sample for the static_rebuild scene (pans 3 px per frame).
int rebuildCameraX(const gfx::Renderer& renderer, uint32_t tick) {
    const int maxCamera = (kMapW * kTile) - renderer.getLogicalWidth();
    return (static_cast<int>(tick) * 3) % (maxCamera > 0 ? maxCamera : 1);
}

/// @brief StaticTilemapLayerCache scene: camera moves every frame, so the cache
/// rebuilds every frame. The cache draws the static layer through
/// LayerType::Static, which sets staticLayerDrawnThisFrame_ and makes
/// presentPartial() fall back to a full-frame present on every frame.
void BenchScene::drawStaticRebuild(gfx::Renderer& renderer) {
    const int cameraX = rebuildCameraX(renderer, tick_);
    renderer.setDisplayOffset(-cameraX, 0);
    const gfx::TileMap4bppDrawSpec layers[1] = { { &gRebuildMap, 0, 0 } };
    gRebuildCache.draw(renderer, cameraX, 0, layers, 1, nullptr, 0);
    renderer.drawSprite(kHero, cameraX + 100, renderer.getLogicalHeight() / 2,
                        Color::White, false);
    renderer.setDisplayOffset(0, 0);
}

/// @brief Room geometry, shared by the room and the ball.
///
/// The room is a diamond: the outermost cells sit 8 px per cell either side of
/// its centre, so 15 cells need 224 px of width and only fit the 320x240 canvas.
/// On the S3's 128x128 panel the room is cut to the largest count that fits and
/// centred, so both boards measure a covered canvas rather than one of them
/// measuring off-screen clipping.
///
/// Computed from the renderer each frame, once here, so the room and the ball
/// cannot drift apart: the ball is placed against the same origin/cells the
/// room (and its snapshot) used.
struct IsoGeometry {
    int cells;
    int originX;
    int originY;
};

IsoGeometry isoGeometry(gfx::Renderer& renderer) {
    const int width = renderer.getLogicalWidth();
    const int height = renderer.getLogicalHeight();
    const bool fits = width >= 2 * (kIsoCells - 1) * kIsoStepPx + 2 * kIsoStepPx;
    IsoGeometry geo;
    geo.cells = fits ? kIsoCells : ((width / 2 - kIsoStepPx) / kIsoStepPx + 1);
    geo.originX = fits ? kIsoOriginX : width / 2;
    geo.originY = fits
        ? kIsoOriginY
        : (height - ((geo.cells - 1) * 2 * (kIsoStepPx / 2) + 16)) / 2 + 8;
    return geo;
}

/// The static floor only: 225 (or fewer) 4bpp diamond sprites. Nothing here
/// moves, which is why P4 can cache the result.
void BenchScene::drawIsoRoom(gfx::Renderer& renderer) {
    const IsoGeometry geo = isoGeometry(renderer);
    for (int iy = 0; iy < geo.cells; ++iy) {
        for (int ix = 0; ix < geo.cells; ++ix) {
            const int centerX = geo.originX + (ix - iy) * kIsoStepPx;
            const int centerY = geo.originY + (ix + iy) * (kIsoStepPx / 2);
            renderer.drawSprite(gIsoTile, centerX - kIsoStepPx, centerY - 3, false);
        }
    }
}

/// The one moving actor, drawn on top of the restored room.
void BenchScene::drawIsoBall(gfx::Renderer& renderer) {
    const IsoGeometry geo = isoGeometry(renderer);
    // Time-based and sub-cell: at 600+ fps a frame-based triangle read as a
    // strobe, and a cell-granular one (one 8 px step every ~100 ms) read as a
    // stutter. A 0.8 s round trip interpolated in 1/16-cell steps is smooth at
    // any frame rate.
    constexpr uint32_t kPeriodMs = 800u;
    constexpr int kSub = 16;
    const uint32_t phase = millis() % kPeriodMs;
    const uint32_t half = kPeriodMs / 2u;
    const uint32_t tri = (phase < half)
        ? static_cast<uint32_t>(static_cast<uint64_t>(phase) * kSub / half)
        : static_cast<uint32_t>(static_cast<uint64_t>(kPeriodMs - phase) * kSub / half);
    const int64_t q = static_cast<int64_t>(tri) * (geo.cells - 1); // 0 .. (cells-1)*kSub
    const int ballCenterX = geo.originX + static_cast<int>(((q - 2 * kSub) * kIsoStepPx) / kSub);
    const int ballCenterY = geo.originY + static_cast<int>(((q + 2 * kSub) * (kIsoStepPx / 2)) / kSub);
    renderer.drawSprite(gBall, ballCenterX - kIsoStepPx, ballCenterY - 10, false);
}

/// Locked camera and an expensive static layer: 225 4bpp sprite draws rebuild
/// the floor every frame. This is the shape StaticLayerSnapshot (P4) targets.
///
/// With P4 on, a warm snapshot restores the room and only the ball is drawn; a
/// cold frame draws the room, captures it BEFORE the ball, then draws the ball -
/// so the ball is never part of what every later frame restores.
void BenchScene::drawIso(gfx::Renderer& renderer) {
    renderer.setDisplayOffset(0, 0);

#if PROBE_STATIC_SNAPSHOT
    if (!gIsoSnapshot.restore(renderer)) {
        // Capture from a known-clean buffer: whatever was on screen before the
        // cold frame (a ball from a previous entry, another scene) must not be
        // baked into the snapshot.
        renderer.getDrawSurface().clearBuffer();
        drawIsoRoom(renderer);
        gIsoSnapshot.capture(renderer);
    }
    drawIsoBall(renderer);
#else
    drawIsoRoom(renderer);
    drawIsoBall(renderer);
#endif
}

/// Forward the static_rebuild cache advice so beginFrame() can skip the clear
/// on frames the cache would restore by memcpy. Other scenes draw no cached
/// tilemap and stay silent, so the clear is never skipped on stale content.
void BenchScene::adviseFramebufferBeforeBeginFrame(gfx::Renderer& renderer) {
    // Only the static_rebuild scene owns a StaticTilemapLayerCache. It rebuilds
    // every frame (camera pans), so this never asks to skip the clear; feeding
    // the same camera sample as draw() keeps the cache and the frame in sync.
    if (gMode != BenchMode::StaticRebuild) {
        return;
    }
    const int cameraX = rebuildCameraX(renderer, tick_);
    const gfx::TileMap4bppDrawSpec layers[1] = { { &gRebuildMap, 0, 0 } };
    gRebuildCache.adviseFramebufferBeforeBeginFrame(renderer, cameraX, 0,
                                                    layers, 1, nullptr, 0);
}

// ---------------------------------------------------------------------------
// Board wiring
// ---------------------------------------------------------------------------

gfx::DisplayConfig gConfig(
    kPanelType,
    DISPLAY_ROTATION,
    PHYSICAL_DISPLAY_WIDTH,
    PHYSICAL_DISPLAY_HEIGHT,
    LOGICAL_WIDTH,
    LOGICAL_HEIGHT,
    X_OFF_SET,
    Y_OFF_SET
);

pr32::input::InputConfig gInputConfig(kBtnUp, kBtnDown, kBtnLeft, kBtnRight, kBtnA, kBtnB);

pr32::core::Engine gEngine(gConfig, gInputConfig);
BenchScene gScene;

/// @brief Prints one boot line through the engine's logger.
///
/// The probe never writes to Serial itself: `logging::log` is the project's
/// output path (it picks the right sink per platform), and a raw Serial call in
/// firmware is the thing that quietly does nothing or blocks on a native build.
void say(const char* format, ...) {
    va_list args;
    va_start(args, format);
    char line[192];
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    logging::log(logging::LogLevel::Info, "%s", line);
}

}  // namespace

void setup() {
    // Optional CPU clock pin, for the throttled arms. Must run before the
    // boot line reads ESP.getCpuFreqMHz(), so it is the first statement.
#if defined(PROBE_CPU_MHZ)
    setCpuFrequencyMhz(PROBE_CPU_MHZ);
#endif
    Serial.begin(115200);
    delay(1500);

    say("# render_baseline_probe chip=%s rev=%u mhz=%u",
        ESP.getChipModel(),
        static_cast<unsigned>(ESP.getChipRevision()),
        static_cast<unsigned>(ESP.getCpuFreqMHz()));
    // gConfig holds the normalized pair (a rotated panel swaps them), so this
    // line reports the window the renderer actually owns.
    say("# panel=%dx%d logical=%dx%d rotation=%d",
        gConfig.physicalWidth, gConfig.physicalHeight,
        gConfig.logicalWidth, gConfig.logicalHeight, gConfig.rotation);
    say("# dirty_regions=%d lines_per_block=%d twelve_bit=%d partial_present=%d",
        static_cast<int>(PIXELROOT32_ENABLE_DIRTY_REGIONS),
        static_cast<int>(PIXELROOT32_TFT_ESPI_LINES_PER_BLOCK),
        static_cast<int>(PIXELROOT32_TFT_12BIT_COLOR),
        static_cast<int>(PIXELROOT32_ENABLE_PARTIAL_PRESENT));
#ifdef SPI_FREQUENCY
    say("# spi_hz=%d", static_cast<int>(SPI_FREQUENCY));
#endif
    say("# scene_seconds=%d warmup_ms=%d", RUN_MODE_SECONDS, RUN_WARMUP_MS);
    say("# one row per second; filter with: grep 'scene='");

    telemetry::setSink(&onFrame);

    // Reserve the static_rebuild cache before Engine::init(): on the classic
    // 320x240 board the 76,800 B cache no longer fits once the TFT sprite and
    // DMA line buffers fragment the heap (allocateForRenderer() after init
    // failed with free_heap ~185 KB). The scene still owns a valid cache.
    const unsigned cacheBytes = static_cast<unsigned>(
        gEngine.getRenderer().getLogicalWidth() *
        gEngine.getRenderer().getLogicalHeight());
    const bool cacheAllocated = gRebuildCache.allocateForRenderer(gEngine.getRenderer());
    say("# static_cache alloc=%d bytes=%u free_heap=%u max_alloc=%u",
        cacheAllocated ? 1 : 0, cacheBytes,
        static_cast<unsigned>(ESP.getFreeHeap()),
        static_cast<unsigned>(ESP.getMaxAllocHeap()));

    gEngine.init();
    say("# engine.init ok free_heap=%u max_alloc=%u",
        static_cast<unsigned>(ESP.getFreeHeap()),
        static_cast<unsigned>(ESP.getMaxAllocHeap()));

    gEngine.setScene(&gScene);
    say("# scene ready");
    gModeStartMs = millis();
    restartWindow(gModeStartMs);
    say("# running");
}

void loop() {
    gEngine.run();
}
