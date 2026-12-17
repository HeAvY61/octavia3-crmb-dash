#include "board_load.h"

#include <string.h>

namespace {

// The other tasks are not asked one by one: what remains is theirs.
LoadPart partOf(const char *name) {
    if (strcmp(name, "lvgl") == 0) return LoadPart::Screen;
    if (strcmp(name, "loopTask") == 0) return LoadPart::Program;
    if (strcmp(name, "can_rx") == 0) return LoadPart::Can;
    if (strcmp(name, "sd_log") == 0 || strcmp(name, "usb_out") == 0) return LoadPart::Card;
    if (strncmp(name, "IDLE", 4) == 0) return LoadPart::Free;
    return LoadPart::Other;
}

} // namespace

void BoardLoad::sample(const TaskTime *tasks, uint32_t count, uint32_t nowUs) {
    if (count > MAX_TASKS) count = MAX_TASKS;
    const uint32_t elapsed = nowUs - atUs_;
    if (started_ && elapsed == 0) return;
    if (started_) {
        for (float &part : part_) part = 0.0f;
        for (float &core : core_) core = 100.0f;
        for (uint32_t i = 0; i < count; ++i) {
            const Kept *before = nullptr;
            for (uint32_t k = 0; k < count_ && before == nullptr; ++k)
                if (kept_[k].id == tasks[i].id) before = &kept_[k];
            if (before == nullptr) continue;
            const float share = static_cast<float>(tasks[i].counterUs - before->counterUs) * 100.0f / static_cast<float>(elapsed);
            const LoadPart part = partOf(tasks[i].name);
            if (part != LoadPart::Other) part_[static_cast<uint8_t>(part)] += share / CORES;
            if (part != LoadPart::Free) continue;
            const uint8_t core = tasks[i].name[4] == '1' ? 1 : 0;
            core_[core] = share < 100.0f ? 100.0f - share : 0.0f;
        }
        float rest = 100.0f;
        for (float part : part_) rest -= part;
        part_[static_cast<uint8_t>(LoadPart::Other)] = rest > 0.0f ? rest : 0.0f;
        known_ = true;
    }
    for (uint32_t i = 0; i < count; ++i) kept_[i] = {tasks[i].id, tasks[i].counterUs};
    count_ = count;
    atUs_ = nowUs;
    started_ = true;
}
