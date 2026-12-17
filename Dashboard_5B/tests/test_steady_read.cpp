// g++ -std=c++17 -Wall -Wextra tests/test_steady_read.cpp -o t && ./t
#include "../src/steady_read.h"
#include <cstdio>

static int checks = 0, failures = 0;
#define CHECK(condition) do { ++checks; if (!(condition)) { ++failures; \
    printf("FAIL %s:%d %s\n", __func__, __LINE__, #condition); } } while (0)

struct Stored { float value; uint32_t atMs; };

static void nothing_in_between() {
    Stored stored = {800, 100};
    float value = 0;
    int reads = 0;
    const uint32_t atMs = steadyRead([&] { return stored.atMs; }, [&] { value = stored.value; ++reads; });
    CHECK(atMs == 100 && value == 800 && reads == 1);
}

// A new answer arrives between the two reads: the old time never stays with the new value.
static void written_before_the_value_is_read() {
    Stored stored = {800, 100};
    float value = 0;
    int reads = 0;
    const uint32_t atMs = steadyRead([&] { return stored.atMs; }, [&] {
        if (++reads == 1) stored = {2500, 150};
        value = stored.value;
    });
    CHECK(atMs == 150 && value == 2500 && reads == 2);
}

static void written_after_the_value_is_read() {
    Stored stored = {800, 100};
    float value = 0;
    int reads = 0;
    const uint32_t atMs = steadyRead([&] { return stored.atMs; }, [&] {
        value = stored.value;
        if (++reads <= 3) stored = {stored.value + 100, stored.atMs + 50};
    });
    CHECK(atMs == 250 && value == 1100 && reads == 4);
}

int main() {
    nothing_in_between();
    written_before_the_value_is_read();
    written_after_the_value_is_read();
    printf("test_steady_read: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
