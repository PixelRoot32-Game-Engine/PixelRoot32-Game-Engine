#ifdef PLATFORM_ESP32CLASSIC

#include <Arduino.h>
#include <drivers/esp32/TFT_eSPI_Drawer.h>
#include <core/Engine.h>
#include <platforms/EngineConfig.h>

#include "CameraDemoScene.h"

namespace pr32 = pixelroot32;

/**
 * @file esp32_classic.h
 * @brief Engine wiring for the classic ESP32 + ILI9341 P1 test board.
 *
 * The panel owns GPIO 2, 4, 14, 15, 16, 22 and 23 (DC, RST, SCLK, CS, BL,
 * MISO, MOSI). Pin 14 is the panel's SPI clock here, so the esp32dev map's
 * BTN_RIGHT = 14 cannot be reused: driving SCLK as an input once the display
 * took it stops the clock and hangs the first present() (handoff §5.1). These
 * six pins come from tools/render_baseline_probe and touch nothing on the panel.
 */
const int BTN_UP = 32;
const int BTN_DOWN = 33;
const int BTN_LEFT = 25;
const int BTN_RIGHT = 26;
const int BTN_A = 27;
const int BTN_B = 13;

pr32::graphics::DisplayConfig config(
    pr32::graphics::DisplayType::ILI9341_2,
    DISPLAY_ROTATION,
    PHYSICAL_DISPLAY_WIDTH,
    PHYSICAL_DISPLAY_HEIGHT,
    // The logical pair mirrors the physical one, as in esp32_dev.h, so
    // DisplayConfig rotates both to 320x240. The env's LOGICAL_* macros size
    // the scene's camera; they are deliberately not passed here or the rotation
    // swap would turn them back into 240x320.
    PHYSICAL_DISPLAY_WIDTH,
    PHYSICAL_DISPLAY_HEIGHT,
    X_OFF_SET,
    Y_OFF_SET
);

pr32::input::InputConfig inputConfig(BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_A, BTN_B); // 6 buttons: Up, Down, Left, Right, A, B

pr32::core::Engine engine(config, inputConfig);

camerademo::CameraDemoScene cameraScene;

void setup() {
    engine.init();
    engine.setScene(&cameraScene);
}

void loop() {
    engine.run();
}

#endif
