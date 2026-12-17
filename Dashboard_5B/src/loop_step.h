#pragma once

#include <stdint.h>

/*
 * V13.1: how long loop() sleeps after its work. It stops the drawing each time it wakes, so it
 * must not wake each millisecond; but it must keep the rhythm of the requests. That is why it
 * sleeps until the next multiple of the step, not for a whole step after the work.
 *
 * No Arduino dependency: tests/test_loop_step.cpp.
 */
constexpr uint32_t untilNextStep(uint32_t nowMs, uint32_t stepMs) { return stepMs - nowMs % stepMs; }
