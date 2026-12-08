/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */
#pragma once

#include "core/Log.h"

#ifdef ESP32
    #include <Arduino.h>
#else
    #include <cstdio>
#endif

/**
 * @namespace pixelroot32::core::logging
 * @brief Platform-specific logging utilities.
 * This namespace provides logging functions that work across different platforms,
 * including ESP32 and native environments.
 *
 * Compatibility include only: the declarations live in core/Log.h and the
 * definitions in platforms/PlatformLog.cpp. Do not redeclare levelToString() or
 * platformPrint() here; a stale inline copy would shadow the real sink in every
 * translation unit that includes this header.
 */
