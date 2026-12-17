#pragma once

#include <stdint.h>

/*
 * V13: how busy the board is, for the page in Settings. The system counts for each task the
 * microseconds in which it has run; the difference between two samples gives the share.
 * Interrupts are counted to the task that they stop. Only a measurement: it changes nothing.
 *
 * No Arduino dependency: tests/test_board_load.cpp.
 */
struct TaskTime {
    const char *name;
    uint32_t id;        // the same for the whole life of the task
    uint32_t counterUs; // 32 bits: starts again after about 71 minutes
};

enum class LoadPart : uint8_t { Screen, Program, Can, Card, Other, Free, Count };
constexpr uint8_t LOAD_PARTS = static_cast<uint8_t>(LoadPart::Count);

class BoardLoad {
public:
    static constexpr uint8_t MAX_TASKS = 32, CORES = 2;

    void reset() { *this = BoardLoad(); }
    void sample(const TaskTime *tasks, uint32_t count, uint32_t nowUs);
    bool known() const { return known_; } // from the second sample
    float core(uint8_t which) const { return which < CORES ? core_[which] : 0.0f; } // percent of the core
    // Percent of the whole board: together they are 100.
    float part(LoadPart which) const { return which < LoadPart::Count ? part_[static_cast<uint8_t>(which)] : 0.0f; }

private:
    struct Kept { uint32_t id, counterUs; };
    Kept kept_[MAX_TASKS] = {};
    uint32_t count_ = 0, atUs_ = 0;
    bool started_ = false, known_ = false;
    float core_[CORES] = {}, part_[LOAD_PARTS] = {};
};
