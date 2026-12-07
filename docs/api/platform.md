# API Reference: Platform Abstractions

> **Source of truth:**
> - `include/core/Log.h`
> - `include/platforms/PlatformMemory.h`
> - `include/platforms/PlatformCapabilities.h`

## Overview

The Platform module provides a hardware abstraction layer (HAL) for the engine. It ensures that platform-specific features (such as reading data stored in Flash) can be used uniformly, while falling back to standard implementations on other platforms (like Windows/Linux via SDL2).

## Key Concepts

### Logging System

A unified logging system that outputs to the Serial console on ESP32 or standard output on PC. It is enabled by defining `PIXELROOT32_DEBUG_MODE=1` in your build flags. If debug mode is disabled, all log macros are stripped by the preprocessor, resulting in zero overhead.

**Log Levels:**
- `PR32_LOG_ERROR(fmt, ...)`: Critical errors.
- `PR32_LOG_WARN(fmt, ...)`: Warnings.
- `PR32_LOG_INFO(fmt, ...)`: General information.
- `PR32_LOG_DEBUG(fmt, ...)`: Verbose debug info.

**Usage Example:**
```cpp
#include "core/Log.h"

void init() {
    PR32_LOG_INFO("Initializing game... Width: %d", 240);
}
```

### Conditional Compilation

The engine uses macros to detect the current platform. You can use these in your own game code if you need platform-specific behavior.

- `PIXELROOT32_PLATFORM_ESP32`: Defined when compiling for any ESP32 variant.
- `PIXELROOT32_PLATFORM_NATIVE`: Defined when compiling for PC (SDL2).

**Usage Example:**
```cpp
#ifdef PIXELROOT32_PLATFORM_ESP32
    // Setup ESP32-specific hardware pins
    pinMode(2, OUTPUT);
#else
    // Setup PC equivalent or mock
    PR32_LOG_INFO("Running on PC emulator");
#endif
```

### Platform Memory (Flash access macros)

`include/platforms/PlatformMemory.h` publishes **Flash-versus-RAM access macros only** — it does not wrap allocation. Everything the engine allocates (framebuffer, render caches, entity pools) comes from the default allocator, which on the ESP32 is internal DRAM.

| Macro | ESP32 / ESP8266 mapping | Native mapping |
|-------|-------------------------|----------------|
| `PIXELROOT32_FLASH_ATTR` | `PROGMEM` | (empty) |
| `PIXELROOT32_STRCMP_P` | `strcmp_P` | `strcmp` |
| `PIXELROOT32_MEMCPY_P` | `memcpy_P` | `memcpy` |
| `PIXELROOT32_READ_BYTE_P`, `_WORD_`, `_DWORD_`, `_FLOAT_`, `_PTR_` | `pgm_read_*` | direct dereference |

**There is no PSRAM allocator.** `PR32_MALLOC_PSRAM`, `PR32_MALLOC_DMA` and `PR32_FREE` do not exist in the engine, and external PSRAM is neither managed nor used by it. A buffer that must live in internal DRAM is reserved with `std::malloc` at the point where its size is known — `Scene::init()` for the render caches — or with the target SDK's own API in game code.

**Usage Example:**
```cpp
#include "platforms/PlatformMemory.h"

// Store data in Flash and read it back the same way on both platforms.
const char message[] PIXELROOT32_FLASH_ATTR = "Hello";
uint8_t first = PIXELROOT32_READ_BYTE_P(message);
```

### Platform Capabilities

Detected hardware capabilities. `PlatformCapabilities::detect()` reports the core topology only — `hasDualCore`, `hasWifi`, `hasBluetooth`, `coreCount`, `audioCoreId`, `mainCoreId`, `audioPriority` — which is what the engine needs to pin the audio task and the game loop.

It carries **no memory fields**: there is no `totalSRAM`, `hasPSRAM` or `hasFPU`. For heap telemetry in a debug build, call `ESP.getFreeHeap()` / `ESP.getHeapSize()` directly; the largest *contiguous* block (`ESP.getMaxAllocHeap()`) is what decides whether a frame-sized buffer can be reserved at all.

> **Note**: For detailed information on the `PlatformCapabilities` struct, refer to the [Core Module](core.md#platformcapabilities).

## Related Documentation

- [API Reference](index.md) - Main index
- [Core Module](core.md) - PlatformCapabilities
- [Configuration](config.md) - Build flags