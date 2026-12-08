/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */
#pragma once

#include <cstdint>

#include "graphics/PresentBands.h"

namespace pixelroot32::graphics {

/**
 * @class DrawSurface
 * @brief Abstract interface for platform-specific drawing operations.
 *
 * This class defines the contract for any graphics driver (e.g., TFT_eSPI for ESP32,
 * SDL2 for Windows). It implements the Bridge pattern, allowing the Renderer to
 * remain platform-agnostic.
 */
class DrawSurface {
public:

    virtual ~DrawSurface() = default;

    /**
     * @brief Initializes the hardware or window.
     */
    virtual void init() = 0;

    /**
     * @brief Sets the display rotation.
     * @param rotation Rotation value. Can be index (0-3) or degrees (0, 90, 180, 270).
     */
    virtual void setRotation(uint16_t rotation) = 0;

    /**
     * @brief Clears the frame buffer (fills with black or background color).
     */
    virtual void clearBuffer() = 0;

    /**
     * @brief Sends the frame buffer to the physical display.
     */
    virtual void sendBuffer() = 0;

    // Drawing Primitives
    /**
     * @brief Draws a filled circle.
     * @param x Center X coordinate.
     * @param y Center Y coordinate.
     * @param radius Radius of the circle.
     * @param color The fill color.
     */
    virtual void drawFilledCircle(int x, int y, int radius, uint16_t color) = 0;

    /**
     * @brief Draws a circle outline.
     * @param x Center X coordinate.
     * @param y Center Y coordinate.
     * @param radius Radius of the circle.
     * @param color The outline color.
     */
    virtual void drawCircle(int x, int y, int radius, uint16_t color) = 0;

    /**
     * @brief Draws a rectangle outline.
     * @param x Top-left X coordinate.
     * @param y Top-left Y coordinate.
     * @param width Width of the rectangle.
     * @param height Height of the rectangle.
     * @param color The outline color.
     */
    virtual void drawRectangle(int x, int y, int width, int height, uint16_t color) = 0;

    /**
     * @brief Draws a filled rectangle.
     * @param x Top-left X coordinate.
     * @param y Top-left Y coordinate.
     * @param width Width of the rectangle.
     * @param height Height of the rectangle.
     * @param color The fill color.
     */
    virtual void drawFilledRectangle(int x, int y, int width, int height, uint16_t color) = 0;

    /**
     * @brief Draws a line between two points.
     * @param x1 Start X coordinate.
     * @param y1 Start Y coordinate.
     * @param x2 End X coordinate.
     * @param y2 End Y coordinate.
     * @param color The line color.
     */
    virtual void drawLine(int x1, int y1, int x2, int y2, uint16_t color) = 0;

    /**
     * @brief Draws a bitmap.
     * @param x Top-left X coordinate.
     * @param y Top-left Y coordinate.
     * @param width Width of the bitmap.
     * @param height Height of the bitmap.
     * @param bitmap Pointer to the bitmap data.
     * @param color The color to draw.
     */
    virtual void drawBitmap(int x, int y, int width, int height, const uint8_t *bitmap, uint16_t color) = 0;

    /**
     * @brief Draws a single pixel.
     * @param x The X coordinate.
     * @param y The Y coordinate.
     * @param color The pixel color.
     */
    virtual void drawPixel(int x, int y, uint16_t color) = 0;

    /**
     * @brief Direct tile write to sprite buffer (optimized for tilemap rendering).
     * 
     * Default implementation returns without doing anything.
     * Override in drivers that expose a directly addressable 8bpp buffer.
     * 
     * @param x Tile X position in sprite coordinates
     * @param y Tile Y position in sprite coordinates
     * @param width Tile width in pixels
     * @param height Tile height in pixels
     * @param data Pointer to 8bpp tile data (one byte per pixel, index into palette)
     */
    virtual void drawTileDirect(uint16_t x, uint16_t y, uint16_t width, uint16_t height, const uint8_t* data) {
        (void)x; (void)y; (void)width; (void)height; (void)data;
    }

    /**
     * @brief Get pointer to sprite buffer for direct manipulation.
     * 
     * Default implementation returns nullptr.
     * Override in drivers that support direct buffer access.
     * 
     * @return Pointer to 8bpp sprite buffer, or nullptr if not supported
     */
    virtual uint8_t* getSpriteBuffer() {
        return nullptr;
    }

    /**
     * @brief Get pointer to the native pixel buffer, RGB565, when the driver
     *        presents that format directly.
     *
     * Used by transition effects when no 8bpp sprite buffer is available.
     * Default implementation returns nullptr.
     *
     * @return Pointer to RGB565 pixel array, or nullptr if not supported.
     */
    virtual uint16_t* getPixelBuffer() {
        return nullptr;
    }

    /**
     * @brief Installs a caller-supplied expansion table for the 8-bit surface.
     *
     * An 8-bit surface stores one byte per pixel and expands each byte to a
     * 16-bit colour while presenting. A driver may do that with a fixed
     * expansion; this hook lets a caller replace it with its own table, so a
     * scene whose bytes are palette indices can present its palette exactly
     * instead of through the driver's default quantisation.
     *
     * @param lut565 256 entries, indexed by surface byte, each holding an
     *               RGB565 colour in the engine's colour convention
     *               (little-endian R5 G6 B5, as `color565()` returns).
     *               The caller keeps ownership; the surface only reads it.
     *               Pass nullptr to restore the driver's default expansion.
     *
     * The table affects every pixel drawn through the 8-bit surface, i.e. it is
     * the whole presentation mapping, not an overlay on it. Call it between
     * presents, never while a transfer is in flight: a change mid-frame would
     * split one frame across two mappings.
     *
     * Drivers without an 8-bit buffer ignore the call; the default
     * implementation here is a no-op, so a surface is never forced to implement
     * it just to support the interface.
     */
    virtual void setPalette8(const uint16_t* lut565) {
        (void)lut565;
    }

    /**
     * @brief Sets the display contrast/brightness.
     * @param level Contrast level (0-255).
     */
    virtual void setContrast(uint8_t level) = 0;

    // Text State Management
    /**
     * @brief Sets the text color.
     * @param color The text color.
     */
    virtual void setTextColor(uint16_t color) = 0;

    /**
     * @brief Sets the text size.
     * @param size The text size multiplier.
     */
    virtual void setTextSize(uint8_t size) = 0;

    /**
     * @brief Sets the cursor position for text drawing.
     * @param x The X coordinate.
     * @param y The Y coordinate.
     */
    virtual void setCursor(int16_t x, int16_t y) = 0;
    // virtual int16_t textWidth(const char* text) = 0;

    /**
     * @brief Converts RGB888 color to RGB565 format.
     * @param r Red component (0-255).
     * @param g Green component (0-255).
     * @param b Blue component (0-255).
     * @return 16-bit color value.
     */
    virtual uint16_t color565(uint8_t r, uint8_t g, uint8_t b) = 0;

    /**
     * @brief Sets the logical display size (rendering resolution).
     * @param w Width of the logical framebuffer.
     * @param h Height of the logical framebuffer.
     */
    virtual void setDisplaySize(int w, int h) = 0;

    /**
     * @brief Sets the physical display size (hardware resolution).
     * 
     * Used when the logical rendering resolution differs from the
     * physical display resolution. The driver will scale output
     * from logical to physical resolution.
     * 
     * @param w Physical display width.
     * @param h Physical display height.
     */
    virtual void setPhysicalSize(int w, int h) {
        // Default implementation: assume no scaling (physical = logical)
        // Override in drivers that support resolution scaling
        (void)w; (void)h;
    }

    /**
     * @brief Sets the display offset (positioning of the active area).
     * @param x X offset.
     * @param y Y offset.
     */
    virtual void setOffset(int x, int y) {
        (void)x; (void)y;
    }

    /**
     * @brief Processes platform events (e.g., SDL window events).
     * @return false if the application should quit, true otherwise.
     */
    virtual bool processEvents() { return true; }

    /**
     * @brief Sends only the given runs of rows to the physical display.
     *
     * A partial present: the caller tracked which rows changed and passes the
     * bands that still have to reach the panel, in logical (framebuffer) rows.
     * It exists because the panel's SPI transfer, not the CPU, is what caps the
     * frame rate on the ESP32 boards this engine targets: a frame whose dirty
     * coverage is 4% of the height can leave 96% of the bus idle.
     *
     * The default implementation ignores the bands and presents the whole
     * frame, which is always correct and is what a driver without row addressing
     * must do. A driver that supports it maps the logical bands to its own rows
     * (scaling included) and must keep the same present contract it has for
     * sendBuffer(): a deferred tail flushed by the next call, and
     * flushPendingTransfers() closing it.
     *
     * Presenting a *subset* is only correct when everything outside the bands is
     * known to still be on the panel, so callers gate on that rather than on the
     * bands alone (see Renderer::endFrame).
     *
     * @param spans Row runs in logical coordinates, half-open and increasing.
     * @param count Number of entries in `spans`.
     */
    virtual void presentBands(const RowSpan* spans, int count) {
        (void)spans;
        (void)count;
        sendBuffer();
    }

    /**
     * @brief Swaps buffers (for double-buffered systems like SDL).
     */
    virtual void present() = 0;

    /**
     * @brief Settles any transfer a previous present() deliberately left in
     *        flight. No-op by default.
     *
     * Exists for drivers that defer the tail of a frame so its bus time
     * overlaps the next frame's work. That deferral assumes a present()
     * follows to close the transaction. A scene that reports
     * `shouldRedrawFramebuffer() == false` breaks the
     * assumption: without this call the bus stays claimed for as long as the
     * scene stays still, locking out every other device on it.
     *
     * Engine calls this on exactly the frames it skips presenting, so drivers
     * that transfer synchronously simply do nothing here.
     */
    virtual void flushPendingTransfers() {}
};

}
