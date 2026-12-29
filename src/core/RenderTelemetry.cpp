/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */
#include "core/RenderTelemetry.h"

namespace pixelroot32::core::telemetry {

namespace {

FrameTelemetry gFrame;
Sink gSink = nullptr;

}  // namespace

void setSink(Sink sink) {
    gSink = sink;
}

Sink sink() {
    return gSink;
}

void beginFrame() {
    const uint32_t nextIndex = gFrame.frameIndex + 1u;
    gFrame = FrameTelemetry{};
    gFrame.frameIndex = nextIndex;
}

void noteUpdate(uint32_t us) {
    gFrame.updateUs = us;
}

void noteEvents(uint32_t us) {
    gFrame.eventsUs = us;
}

void noteDraw(uint32_t drawUs, uint32_t clearUs) {
    gFrame.drawUs = drawUs;
    gFrame.clearUs = clearUs;
}

void noteClear(uint32_t us) {
    gFrame.clearUs = us;
}

void notePresent(uint32_t us) {
    gFrame.presentUs = us;
}

void notePresentBanded(bool banded) {
    gFrame.presentedBanded = banded;
}

void noteBus(uint32_t setupUs, uint32_t scaleUs, uint32_t pushUs,
             uint32_t waitUs, uint32_t endUs, uint32_t totalUs, uint32_t bytes) {
    gFrame.busSetupUs = setupUs;
    gFrame.busScaleUs = scaleUs;
    gFrame.busPushUs = pushUs;
    gFrame.busWaitUs = waitUs;
    gFrame.busEndUs = endUs;
    gFrame.busTotalUs = totalUs;
    gFrame.busBytes = bytes;
}

void noteDirty(uint32_t markedCells, uint32_t totalCells) {
    gFrame.dirtyMarkedCells = markedCells;
    gFrame.dirtyTotalCells = totalCells;
}

void finalizeFrame(bool redrew) {
    gFrame.redrew = redrew;
    if (gSink != nullptr) {
        gSink(gFrame);
    }
}

const FrameTelemetry& currentFrame() {
    return gFrame;
}

float dirtyRatio() {
    if (gFrame.dirtyTotalCells == 0) {
        return 0.0f;
    }
    return static_cast<float>(gFrame.dirtyMarkedCells) /
           static_cast<float>(gFrame.dirtyTotalCells);
}

}  // namespace pixelroot32::core::telemetry
