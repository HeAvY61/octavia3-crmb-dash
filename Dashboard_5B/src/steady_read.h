#pragma once

#include <stdint.h>

/*
 * Reads a value together with the time when it was received. loop() can interrupt the
 * LVGL task between the two, with a newer answer: then both are read again, so that an
 * old time never stays with a new value. The writer stores the time after the value.
 * No Arduino dependency: tests/test_steady_read.cpp.
 */
template <class ReadTime, class ReadValue>
uint32_t steadyRead(ReadTime time, ReadValue value) {
    uint32_t atMs;
    do {
        atMs = time();
        value();
    } while (time() != atMs);
    return atMs;
}
