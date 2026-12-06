/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */

#include "core/Log.h"
#include "platforms/EngineConfig.h"

#ifdef ESP32
    #include <Arduino.h>
    #include <cstring>
#else
    #include <cstdio>
#endif

/**
 * @namespace pixelroot32::core::logging
 * @brief Platform-specific logging utilities.
 * This namespace provides logging functions that work across different platforms,
 * including ESP32 and native environments.
 */
namespace pixelroot32::core::logging
{
    /**
     * @brief Converts a log level to its string representation.
     * @param level The log level to convert.
     * @return A string representation of the log level.
     */
    const char* levelToString(LogLevel level)
    {
        switch(level)
        {
            case LogLevel::Info:    return "[INFO] ";
            case LogLevel::Profiling: return "[PROFILING] ";
            case LogLevel::Warning: return "[WARN] ";
            case LogLevel::Error:   return "[ERROR] ";
        }
        return "";
    }

    /**
     * @brief Prints text to the platform-specific output.
     * @param text The text to print.
     */
    void platformPrint(const char* text)
    {
    #ifdef ESP32
        if (text == nullptr) {
            return;
        }
        #if defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT
        // On a native-USB board Serial is USBCDC, whose write() spins until the
        // host drains the CDC FIFO while holding its TX lock. If the monitor is
        // closed or stalled that freezes the frame loop, so never hand write()
        // more than availableForWrite() just reported: write in bounded chunks
        // and drop whatever the host is not ready for. A lost log line is fine;
        // a stalled engine is not.
        size_t remaining = std::strlen(text);
        const uint8_t* cursor = reinterpret_cast<const uint8_t*>(text);
        while (remaining > 0) {
            int writable = Serial.availableForWrite();
            if (writable <= 0) {
                return; // host not draining; drop the rest instead of blocking
            }
            size_t chunk = remaining < static_cast<size_t>(writable)
                               ? remaining
                               : static_cast<size_t>(writable);
            size_t written = Serial.write(cursor, chunk);
            if (written == 0) {
                return; // disconnected mid-write; nothing else can go out
            }
            cursor += written;
            remaining -= written;
        }
        #else
        // On a UART (HardwareSerial) the TX ring is small but drains in a few
        // milliseconds even with no reader, so print() blocking is bounded and
        // keeps a multi-call log line whole. The unbounded spin that would cut
        // the tail off is specific to USBCDC, handled above.
        Serial.print(text);
        #endif
    #else
        printf("%s", text);
        fflush(stdout); // ensure immediate output on native builds
    #endif
    }

    /**
     * @brief Internal logging function that handles formatted message output.
     * Only performs formatting and output when config::EnableLogging is true.
     * @param level The log level for the message.
     * @param fmt The format string (printf-style).
     * @param args The va_list of arguments for the format string.
     */
    void logInternal(LogLevel level, const char* fmt, va_list args)
    {
        if constexpr (pixelroot32::platforms::config::EnableLogging) {
            char buffer[256];
            std::vsnprintf(buffer, sizeof(buffer), fmt, args);

            platformPrint(levelToString(level));
            platformPrint(buffer);
            platformPrint("\n");
        } else {
            (void)level;
            (void)fmt;
            (void)args;
        }
    }
} // namespace pixelroot32::core::logging