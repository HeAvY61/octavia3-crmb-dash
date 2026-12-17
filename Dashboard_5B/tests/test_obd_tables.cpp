// PC tests: g++ -std=c++17 -Wall -Wextra tests/test_obd_tables.cpp src/obd/tables.cpp -o test_tables
// The tests/ folder is not compiled by Arduino. For those who add or change an identifier in
// src/obd/tables.h: the mistakes that the compiler cannot see.
#include "../src/obd/tables.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <utility>

using namespace obd;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static int bytesOf(Raw raw) { return raw == Raw::U8 ? 1 : raw == Raw::U32 ? 4 : 2; }

static void every_source_only_reads_and_is_written_right() {
    std::set<std::pair<uint32_t, int>> seen;
    for (const Candidate &c : CANDIDATES) {
        char name[16];
        if (c.service == READ_DID) snprintf(name, sizeof(name), "22 %04X", c.id);
        else snprintf(name, sizeof(name), "01 %02X", c.id);
        if (strcmp(name, c.name) != 0) printf("  %s should be %s\n", c.name, name);
        CHECK(strcmp(name, c.name) == 0);
        CHECK(c.service == MODE_01 || c.service == READ_DID); // the board never writes
        CHECK(c.service == READ_DID || isLongPid(c.id));
        CHECK(c.service != READ_DID || c.length <= 4);         // a DID must fit in one frame
        CHECK(c.offset + bytesOf(c.raw) <= c.length);
        CHECK(c.divisor != 0);
        CHECK(isPageSignal(c.signal));
        CHECK(seen.insert({static_cast<uint32_t>(c.service) << 16 | c.id, static_cast<int>(c.signal)}).second);
    }
}
static void the_rounds_ask_only_what_has_a_source() {
    std::set<int> dpf, rare;
    for (ObdSignal s : DPF_PAGE) { CHECK(hasCandidate(s)); dpf.insert(static_cast<int>(s)); }
    for (ObdSignal s : RARE_PAGE) { CHECK(hasCandidate(s)); rare.insert(static_cast<int>(s)); }
    for (ObdSignal s : EGT_PAGE) CHECK(dpf.count(static_cast<int>(s)) == 1);
    for (int s : dpf) CHECK(rare.count(s) == 1); // the log has everything that a page shows
    for (const Wish &w : WISHES) CHECK(w.pid != 0 || hasCandidate(w.signal));
}
static void every_pid_is_once_and_has_its_name() {
    std::set<int> pids;
    for (const PidDefinition &p : PIDS) {
        char name[8]; snprintf(name, sizeof(name), "01 %02X", p.pid);
        CHECK(strcmp(name, p.name) == 0); CHECK(pids.insert(p.pid).second); CHECK(p.length <= 4); CHECK(!isPageSignal(p.signal));
        const uint8_t payload[4] = {1, 2, 3, 4}; CHECK(std::isfinite(decode(p.pid, payload))); // has its formula
    }
    for (uint8_t pid : EXTRA_PIDS) { CHECK(pids.insert(pid).second); CHECK(extraIndex(pid) < OBD_EXTRA_COUNT); }
    const uint8_t some[4] = {}; CHECK(std::isnan(decode(0x99, some))); CHECK(extraIndex(0x0C) == OBD_EXTRA_COUNT);
    for (uint8_t pid : WARNING_PIDS) CHECK(pids.count(pid) == 1);
}
static void known_values_are_decoded() {
    float v = 0;
    const auto of = [&](uint8_t service, uint16_t id, ObdSignal signal, const uint8_t *d, uint8_t n) {
        for (const Candidate &c : CANDIDATES) if (c.service == service && c.id == id && c.signal == signal) return decode(c, d, n, v);
        return false;
    };
    const uint8_t soot[] = {0x04, 0xD2}; CHECK(of(READ_DID, 0x114F, ObdSignal::SootCalculated, soot, 2) && std::fabs(v - 12.34f) < 0.001f);
    const uint8_t measured[] = {0xFE, 0x0C}; CHECK(of(READ_DID, 0x114E, ObdSignal::SootMeasured, measured, 2) && std::fabs(v + 5.0f) < 0.001f);
    const uint8_t distance[] = {0x00, 0x03, 0x0D, 0x40}; CHECK(of(READ_DID, 0x1156, ObdSignal::DpfDistance, distance, 4) && std::fabs(v - 200.0f) < 0.001f);
    const uint8_t egt[] = {0x0A, 0xAB}; CHECK(of(READ_DID, EGT4_DID, ObdSignal::Egt4, egt, 2) && std::fabs(v) < 0.001f);
    const uint8_t absent[9] = {0x02, 0x0D, 0x48}; CHECK(!of(MODE_01, 0x78, ObdSignal::Egt1, absent, 9)); // the sensor is not announced
    CHECK(!of(READ_DID, 0x114F, ObdSignal::SootCalculated, soot, 1));                                     // another length
    CHECK(!plausible(ObdSignal::SootCalculated, 600)); CHECK(plausible(ObdSignal::Egt1, 930));
}

int main() {
    every_source_only_reads_and_is_written_right(); the_rounds_ask_only_what_has_a_source(); every_pid_is_once_and_has_its_name(); known_values_are_decoded();
    printf(failures ? "%d FAILED\n" : "ALL PASSED\n", failures);
    return failures != 0;
}
