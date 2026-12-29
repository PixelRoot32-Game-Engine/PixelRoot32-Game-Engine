/*
 * Copyright (c) 2026 PixelRoot32
 * Licensed under the MIT License
 */

/**
 * @file test_render_telemetry.cpp
 * @brief Contract of the per-frame telemetry record.
 *
 * The module is a plain accumulator, so what needs pinning is the part callers
 * rely on: a frame record starts clean, the index advances (and keeps advancing
 * across skipped frames), every note lands in its own field, the sink fires once
 * with the record that was just filled, and nothing is emitted when no sink is
 * installed.
 */

#include <unity.h>

#include "core/RenderTelemetry.h"

using pixelroot32::core::telemetry::FrameTelemetry;
using pixelroot32::core::telemetry::beginFrame;
using pixelroot32::core::telemetry::currentFrame;
using pixelroot32::core::telemetry::dirtyRatio;
using pixelroot32::core::telemetry::finalizeFrame;
using pixelroot32::core::telemetry::noteBus;
using pixelroot32::core::telemetry::noteClear;
using pixelroot32::core::telemetry::noteDirty;
using pixelroot32::core::telemetry::noteDraw;
using pixelroot32::core::telemetry::noteEvents;
using pixelroot32::core::telemetry::notePresent;
using pixelroot32::core::telemetry::notePresentBanded;
using pixelroot32::core::telemetry::noteUpdate;
using pixelroot32::core::telemetry::setSink;

namespace {

FrameTelemetry gCaptured;
uint32_t gCaptureCount = 0;

void captureSink(const FrameTelemetry& frame) {
    gCaptured = frame;
    ++gCaptureCount;
}

void detachAndReset() {
    setSink(nullptr);
    gCaptured = FrameTelemetry{};
    gCaptureCount = 0;
}

}  // namespace

void setUp(void) {
    detachAndReset();
}

void tearDown(void) {
    setSink(nullptr);
}

/// A frame starts from zero: nothing leaks in from the previous one.
void test_beginFrame_clearsPerFrameFields() {
    beginFrame();
    noteUpdate(100);
    noteBus(1, 2, 3, 4, 5, 6, 7);
    noteDirty(9, 90);
    finalizeFrame(true);

    beginFrame();
    const FrameTelemetry& frame = currentFrame();
    TEST_ASSERT_EQUAL_UINT32(0u, frame.updateUs);
    TEST_ASSERT_EQUAL_UINT32(0u, frame.busTotalUs);
    TEST_ASSERT_EQUAL_UINT32(0u, frame.dirtyMarkedCells);
    TEST_ASSERT_FALSE(frame.redrew);
    TEST_ASSERT_FALSE(frame.presentedBanded);
}

/// The index advances once per beginFrame(), including frames that skip drawing.
void test_frameIndex_advances() {
    beginFrame();
    const uint32_t first = currentFrame().frameIndex;
    finalizeFrame(false);
    beginFrame();
    TEST_ASSERT_EQUAL_UINT32(first + 1u, currentFrame().frameIndex);
    finalizeFrame(true);
    beginFrame();
    TEST_ASSERT_EQUAL_UINT32(first + 2u, currentFrame().frameIndex);
}

/// Every note lands in its own field, and the sink sees the filled record.
void test_notes_reachTheSink() {
    setSink(&captureSink);

    beginFrame();
    noteUpdate(110);
    noteEvents(20);
    noteDraw(9000, 700);
    notePresent(21000);
    notePresentBanded(true);
    noteBus(120, 3000, 800, 16000, 400, 23040, 115200);
    noteDirty(120, 900);
    finalizeFrame(true);

    TEST_ASSERT_EQUAL_UINT32(1u, gCaptureCount);
    TEST_ASSERT_TRUE(gCaptured.redrew);
    TEST_ASSERT_EQUAL_UINT32(110u, gCaptured.updateUs);
    TEST_ASSERT_EQUAL_UINT32(20u, gCaptured.eventsUs);
    TEST_ASSERT_EQUAL_UINT32(9000u, gCaptured.drawUs);
    TEST_ASSERT_EQUAL_UINT32(700u, gCaptured.clearUs);
    TEST_ASSERT_EQUAL_UINT32(21000u, gCaptured.presentUs);
    TEST_ASSERT_TRUE(gCaptured.presentedBanded);
    TEST_ASSERT_EQUAL_UINT32(120u, gCaptured.busSetupUs);
    TEST_ASSERT_EQUAL_UINT32(3000u, gCaptured.busScaleUs);
    TEST_ASSERT_EQUAL_UINT32(800u, gCaptured.busPushUs);
    TEST_ASSERT_EQUAL_UINT32(16000u, gCaptured.busWaitUs);
    TEST_ASSERT_EQUAL_UINT32(400u, gCaptured.busEndUs);
    TEST_ASSERT_EQUAL_UINT32(23040u, gCaptured.busTotalUs);
    TEST_ASSERT_EQUAL_UINT32(115200u, gCaptured.busBytes);
    TEST_ASSERT_EQUAL_UINT32(120u, gCaptured.dirtyMarkedCells);
    TEST_ASSERT_EQUAL_UINT32(900u, gCaptured.dirtyTotalCells);
}

/// noteClear() is the path Renderer uses; it must not disturb the other fields.
void test_noteClear_leavesDrawAlone() {
    beginFrame();
    noteDraw(5000, 0);
    noteClear(640);
    TEST_ASSERT_EQUAL_UINT32(5000u, currentFrame().drawUs);
    TEST_ASSERT_EQUAL_UINT32(640u, currentFrame().clearUs);
}

/// A later noteClear() overwrites an earlier one instead of accumulating.
void test_noteClear_isIdempotentPerFrame() {
    beginFrame();
    noteClear(100);
    noteClear(250);
    TEST_ASSERT_EQUAL_UINT32(250u, currentFrame().clearUs);
}

/// With no sink attached, finalizeFrame() records the frame and emits nothing.
void test_finalize_withoutSink_isSilent() {
    beginFrame();
    noteUpdate(55);
    finalizeFrame(false);
    TEST_ASSERT_EQUAL_UINT32(0u, gCaptureCount);
    TEST_ASSERT_FALSE(currentFrame().redrew);
    TEST_ASSERT_EQUAL_UINT32(55u, currentFrame().updateUs);
}

/// detaching the sink stops delivery but keeps the record readable.
void test_setSink_nullptr_detaches() {
    setSink(&captureSink);
    beginFrame();
    finalizeFrame(true);
    TEST_ASSERT_EQUAL_UINT32(1u, gCaptureCount);

    setSink(nullptr);
    beginFrame();
    finalizeFrame(true);
    TEST_ASSERT_EQUAL_UINT32(1u, gCaptureCount);
}

/// The ratio is guarded: an unknown grid reports 0 rather than dividing by zero.
void test_dirtyRatio_handlesEmptyGrid() {
    beginFrame();
    TEST_ASSERT_EQUAL_FLOAT(0.0f, dirtyRatio());

    noteDirty(0, 900);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, dirtyRatio());

    noteDirty(450, 900);
    TEST_ASSERT_EQUAL_FLOAT(0.5f, dirtyRatio());

    noteDirty(900, 900);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, dirtyRatio());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_beginFrame_clearsPerFrameFields);
    RUN_TEST(test_frameIndex_advances);
    RUN_TEST(test_notes_reachTheSink);
    RUN_TEST(test_noteClear_leavesDrawAlone);
    RUN_TEST(test_noteClear_isIdempotentPerFrame);
    RUN_TEST(test_finalize_withoutSink_isSilent);
    RUN_TEST(test_setSink_nullptr_detaches);
    RUN_TEST(test_dirtyRatio_handlesEmptyGrid);
    return UNITY_END();
}
