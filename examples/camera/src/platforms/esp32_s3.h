#ifdef PLATFORM_ESP32S3

#include <Arduino.h>
#include <drivers/esp32/TFT_eSPI_Drawer.h>
#include <core/Engine.h>
#include <platforms/EngineConfig.h>

#include "CameraDemoScene.h"

namespace pr32 = pixelroot32;

/**
 * @file esp32_s3.h
 * @brief Engine wiring for the ESP32-S3 + ST7735 P1 test board.
 *
 * The panel owns GPIO 9, 10, 11, 12, 13 and 38 (MISO/CS, DC, RST, MOSI, SCLK,
 * BL). On the S3, 19/20 are native USB and 26-32 go to flash, so the button map
 * has to stay off both: these six pins come from tools/render_baseline_probe
 * and are what that board actually runs with.
 */
const int BTN_UP = 4;
const int BTN_DOWN = 5;
const int BTN_LEFT = 6;
const int BTN_RIGHT = 7;
const int BTN_A = 15;
const int BTN_B = 16;

pr32::graphics::DisplayConfig config(
    pr32::graphics::DisplayType::ST7735,
    DISPLAY_ROTATION,
    PHYSICAL_DISPLAY_WIDTH,
    PHYSICAL_DISPLAY_HEIGHT,
    // Mirrors esp32_dev.h: the logical pair follows the physical one. The S3
    // panel is not rotated, so 128x128 is also the scene's canvas.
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
