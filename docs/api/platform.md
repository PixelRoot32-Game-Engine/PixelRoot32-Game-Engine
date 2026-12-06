# API Reference: Platform Abstractions

> **Source of truth:**
> - `include/core/Log.h`
> - `include/platforms/PlatformLog.h`
> - `include/platforms/PlatformMemory.h`
> - `include/platforms/PlatformCapabilities.h`

## Overview

The Platform module provides a hardware abstraction layer (HAL) for the engine. It ensures that platform-specific features (like memory allocation on the ESP32) can be used optimally, while falling back to standard implementations on other platforms (like Windows/Linux via SDL2).

## Key Concepts

### Logging System

A unified logging system that outputs to the Serial console on ESP32 or standard output on PC. It is enabled by defining `PIXELROOT32_DEBUG_MODE` in your build flags (or in `EngineConfig.h`). If debug mode is disabled, every `log()` call compiles to a no-op, resulting in zero overhead. The API lives in `include/core/Log.h` under the `pixelroot32::core::logging` namespace, and `include/platforms/PlatformLog.h` is a declaration-only compatibility include over it.

**Log Levels:**

`LogLevel` (`pixelroot32::core::logging::LogLevel`) has exactly these values:
- `LogLevel::Info`: General information.
- `LogLevel::Profiling`: Performance and timing measurements.
- `LogLevel::Warning`: Recoverable problems worth surfacing.
- `LogLevel::Error`: Critical errors.

**Functions:**

- `void log(LogLevel level, const char* fmt, ...)`: Formatted output at an explicit level.
- `void log(const char* fmt, ...)`: Shorthand that logs at `LogLevel::Info`.

**Usage Example:**
```cpp
#include "core/Log.h"

using pixelroot32::core::logging::LogLevel;
using pixelroot32::core::logging::log;

void init() {
    log("Initializing game... Width: %d", 240);          // Info shorthand
    log(LogLevel::Warning, "Low memory: %d bytes", 512); // Explicit level
}
```

**Transport:**

`platformPrint()` in `src/platforms/PlatformLog.cpp` selects the sink per platform:
- ESP32 with native USB CDC (`ARDUINO_USB_CDC_ON_BOOT`): Writes only in chunks bounded by `Serial.availableForWrite()` and drops the remainder when the host is not draining. A closed or stalled serial monitor cannot freeze the frame loop.
- ESP32 with UART (all other ESP32 builds): Routes to `Serial.print()`. Blocking is bounded by the TX ring draining and keeps a multi-call log line whole.
- Native: Routes to `printf()` followed by `fflush(stdout)`.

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
    pixelroot32::core::logging::log("Running on PC emulator");
#endif
```

### Platform Memory Allocation

On the ESP32, standard `malloc` and `new` allocate from the default internal RAM. However, the ESP32 also has external PSRAM and faster internal IRAM. The `PlatformMemory` macros abstract these platform-specific allocations. On PC, these macros safely fall back to standard `malloc`/`free`.

| Macro | Description |
|-------|-------------|
| `PR32_MALLOC(size)` | Standard allocation (internal RAM). |
| `PR32_MALLOC_PSRAM(size)` | Allocates in external PSRAM (if available). Great for large tilemaps or audio buffers. |
| `PR32_MALLOC_DMA(size)` | Allocates DMA-capable memory. Required for SPI display buffers. |
| `PR32_FREE(ptr)` | Safely frees memory allocated by any of the above macros. |

**Usage Example:**
```cpp
#include "platforms/PlatformMemory.h"

// Allocate a large buffer in PSRAM to save precious internal RAM
uint8_t* largeBuffer = (uint8_t*)PR32_MALLOC_PSRAM(1024 * 1024);

if (largeBuffer != nullptr) {
    // Use buffer...
    PR32_FREE(largeBuffer);
}
```

### Platform Capabilities

Detected hardware capabilities, such as the number of CPU cores and recommended audio task pinning. 

> **Note**: For detailed information on the `PlatformCapabilities` struct, refer to the [Core Module](core.md#platformcapabilities).

## Related Documentation

- [API Reference](index.md) - Main index
- [Core Module](core.md) - PlatformCapabilities
- [Configuration](config.md) - Build flags