# FrameTelemetry

<Badge type="info" text="Struct" />

**Source:** `RenderTelemetry.h`

## Description

One frame's timing breakdown. Plain data; no ownership.

## Properties

| Name | Type | Description |
|------|------|-------------|
| `frameIndex` | `uint32_t` | Frames since boot, counted by beginFrame(). |
| `redrew` | `bool` | False when the engine skipped draw()/present(). |
| `presentedBanded` | `bool` | True when the present sent row bands, not the full window. |
| `updateUs` | `uint32_t` | Input + scene update. |
| `eventsUs` | `uint32_t` | Platform event poll (DrawSurface::processEvents). |
| `drawUs` | `uint32_t` | Engine::draw() wall time, clear included. |
| `clearUs` | `uint32_t` | Subset of drawUs spent in Renderer::beginFrame(). |
| `presentUs` | `uint32_t` | DrawSurface::present() wall time. |
| `busSetupUs` | `uint32_t` | startWrite + setAddrWindow. |
| `busScaleUs` | `uint32_t` | 8bpp -> RGB565/RGB444 line assembly. |
| `busPushUs` | `uint32_t` | pushPixelsDMA submission. |
| `busWaitUs` | `uint32_t` | dmaWait(); includes the deferred tail of the previous frame. |
| `busEndUs` | `uint32_t` | endWrite(); likewise the previous frame's tail. |
| `busTotalUs` | `uint32_t` | Whole sendBufferScaled() call. |
| `busBytes` | `uint32_t` | Bytes handed to the panel for this frame. |
| `dirtyMarkedCells` | `uint32_t` | Cells the previous frame touched. |
| `dirtyTotalCells` | `uint32_t` | Cells in the dirty grid (0 when regions are off). |
