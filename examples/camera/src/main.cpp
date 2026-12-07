#ifdef PLATFORM_NATIVE
#include "platforms/native.h"
#elif defined(PLATFORM_ESP32CLASSIC)
#include "platforms/esp32_classic.h"
#elif defined(PLATFORM_ESP32S3)
#include "platforms/esp32_s3.h"
#else
// PLATFORM_ESP32DEV and the ST7789 240x240 board this example shipped with.
#include "platforms/esp32_dev.h"
#endif
