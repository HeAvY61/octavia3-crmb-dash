// PC test: g++ -std=c++17 -Wall -Wextra -pthread tests/test_log_reader.cpp src/log_format.cpp src/obd_extra.cpp src/can_capture.cpp src/screen_shot.cpp -o test_reader
// Not compiled by Arduino. What the network takes from the card, through the real LogWriter
// and a simulated card; and the rule that only copied logs are deleted.
#include "../src/sd_logger.cpp"
#include <cstdio>
#include <string>
#include <thread>
#include <vector>
#include "fakes/fake_card.h"

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static LogTime day(int y, int m, int d) {
    LogTime t; t.rtcValid = true; t.year = static_cast<uint16_t>(y); t.month = static_cast<uint8_t>(m); t.day = static_cast<uint8_t>(d); return t;
}
struct Bench {
    FakeCard card; LogWriter writer; uint32_t now = 0;
    std::vector<char> rows = std::vector<char>(16384), events = std::vector<char>(16384), blocks = std::vector<char>(LogReader::MEMORY_BYTES);
    std::vector<CopiedList::Entry> copied = std::vector<CopiedList::Entry>(CopiedList::ENTRIES);
    LogReader &r = writer.reader;
    Bench() { writer.begin(card, rows.data(), events.data(), 16384); writer.setReader(blocks.data(), copied.data()); writer.setBuildDate("Dec  1 2026"); }
    void turns(int n = 1) { for (int i = 0; i < n; ++i) { now += 10; writer.poll(now); } }
    struct Got { bool asked = false, ended = false; ReadEnd end = ReadEnd::Done; std::string text; size_t blocks = 0; };
    // The network task: asks, reads all, closes. After "stopAfter" blocks it leaves.
    Got get(ReadWant want, const std::string &name = "", uint64_t number = 0, size_t stopAfter = SIZE_MAX) {
        Got got; got.asked = r.ask(want, name.c_str(), number); if (!got.asked) return got;
        for (int i = 0; i < 5000 && got.blocks < stopAfter; ++i) {
            const char *data; size_t size;
            const ReadNext next = r.next(data, size);
            if (next == ReadNext::End) { got.ended = true; got.end = r.ended(); break; }
            if (next == ReadNext::Wait) { turns(); continue; }
            got.text.append(data, size); ++got.blocks; r.release();
        }
        r.close(); return got;
    }
};
static std::string content(size_t size) { std::string s(size, ' '); for (size_t i = 0; i < size; ++i) s[i] = static_cast<char>(i * 2654435761u >> 24); return s; }

static void the_list() {
    Bench b; b.turns(2);
    CHECK(b.get(ReadWant::List).text == "{\"files\":[]}");
    b.card.files["/LOG/20261216_115000.csv"] = "12345"; b.card.files["/LOG/20261216_115000_EV.csv"] = "1"; b.card.files["/LOG/CAN_20261216_115000.log"] = "";
    b.card.files["/LOG/my notes.txt"] = "mine"; b.card.files["/LOG/COPIED.TXT"] = "LOG/20261216_115000.csv 5\n"; b.card.files["/SHOT/else.bmp"] = "x";
    b.card.unmount(); b.card.present = true; Bench c; c.card.files = b.card.files; c.turns(2);
    const Bench::Got got = c.get(ReadWant::List);
    CHECK(got.ended && got.end == ReadEnd::Done);
    CHECK(got.text == "{\"files\":[{\"name\":\"LOG/20261216_115000.csv\",\"kind\":\"log\",\"bytes\":5,\"busy\":false,\"copied\":true},"
                      "{\"name\":\"LOG/20261216_115000_EV.csv\",\"kind\":\"events\",\"bytes\":1,\"busy\":false,\"copied\":false},"
                      "{\"name\":\"LOG/CAN_20261216_115000.log\",\"kind\":\"capture\",\"bytes\":0,\"busy\":false,\"copied\":false}]}");
    char shot[SHOT_NAME_SIZE]; formatShotFileName("Dash", day(2026, 12, 16), 1, 0, shot, sizeof(shot));
    for (int i = 0; i < 700; ++i) { char n[40]; snprintf(n, sizeof(n), "/LOG/LOG%05d.csv", i + 1); c.card.files[n] = std::string(static_cast<size_t>(i), 'x'); }
    c.card.files[shot] = "picture"; const Bench::Got many = c.get(ReadWant::List); size_t names = 0;
    for (size_t at = 0; (at = many.text.find("{\"name\"", at)) != std::string::npos; ++at) ++names;
    CHECK(names == 704 && many.blocks >= 4 && many.text.find("\"kind\":\"shot\",\"bytes\":7") != std::string::npos && many.text.find("},]") == std::string::npos);
    c.card.noShots = true; CHECK(c.get(ReadWant::List).ended); // a card without /SHOT
    CHECK(!c.card.misuse && !c.card.listing && c.card.reading.empty());
}

static void a_file() {
    Bench b; const std::string whole = content(100000); b.card.files["/LOG/20261216_115000.csv"] = whole; b.card.files["/LOG/LOG00001.csv"] = ""; b.turns(2);
    const std::string name = "LOG/20261216_115000.csv";
    const Bench::Got all = b.get(ReadWant::File, name); CHECK(all.end == ReadEnd::Done && all.text == whole && all.blocks == 7);
    CHECK(b.get(ReadWant::File, name, 4096).text == whole.substr(4096));
    const Bench::Got nothing = b.get(ReadWant::File, name, 100000); CHECK(nothing.ended && nothing.end == ReadEnd::Done && nothing.text.empty());
    CHECK(b.get(ReadWant::File, name, 100001).end == ReadEnd::Size);
    CHECK(b.get(ReadWant::File, "LOG/LOG00001.csv").end == ReadEnd::Done);
    b.card.files["/LOG/COPIED.TXT"] = "x"; b.card.files["/secret.csv"] = "x"; b.card.files["/LOG/notes.txt"] = "x";
    for (const char *bad : {"LOG/20261216_115001.csv", "LOG/COPIED.TXT", "LOG/notes.txt", "LOG/../secret.csv", "../secret.csv", "secret.csv", "", "/", "LOG/", "SHOT/20261216_115000.csv",
                            "LOG/LOG/20261216_115000.csv", "LOG/a very long name that nobody ever wrote on this card, so it is not one of ours.csv"})
        CHECK(b.get(ReadWant::File, bad).end == ReadEnd::NotFound);
    CHECK(!b.card.misuse && b.card.reading.empty());
}

static void while_writing() {
    Bench b; b.turns(2); LogRow row; row.time = day(2026, 12, 16); b.writer.addRow(row, b.now); b.now += 6000; b.turns(3);
    const std::string open = std::string(b.writer.name.load()).substr(1); CHECK(b.card.files.count("/" + open) == 1);
    CHECK(b.get(ReadWant::File, open).end == ReadEnd::Busy);
    CHECK(b.get(ReadWant::List).text.find("\"busy\":true") != std::string::npos);
    // A long reading does not stop the log: the rows reach the card as before.
    b.card.files["/LOG/LOG00001.csv"] = content(2000000); const uint32_t before = b.writer.written; CHECK(b.r.ask(ReadWant::File, "LOG/LOG00001.csv", 0));
    for (int i = 0; i < 900; ++i) { const char *d; size_t n; if (b.r.next(d, n) == ReadNext::Block) b.r.release(); if (i % 10 == 0) b.writer.addRow(row, b.now); b.turns(); }
    CHECK(b.writer.written > before + 30 && b.writer.dropped == 0); b.r.close(); b.turns();
    CHECK(!b.card.misuse);
}

static void given_up_and_broken() {
    Bench b; b.card.files["/LOG/LOG00001.csv"] = content(200000); b.turns(2); const std::string name = "LOG/LOG00001.csv";
    b.get(ReadWant::File, name, 0, 2); CHECK(!b.r.ask(ReadWant::List, "", 0)); // the PC left; the card task has not noticed yet
    b.turns(2); CHECK(b.card.reading.empty() && b.get(ReadWant::File, name).text.size() == 200000);
    b.get(ReadWant::List, "", 0, 0); b.turns(2); CHECK(!b.card.listing && b.get(ReadWant::List).ended);
    const int reads = b.card.reads; CHECK(b.r.ask(ReadWant::File, name.c_str(), 0)); b.turns(50); // nobody takes the blocks
    CHECK(b.card.reads == reads + 2 && !b.writer.hurry()); b.r.close(); CHECK(b.writer.hurry()); b.turns(); CHECK(!b.writer.hurry() && b.card.reading.empty());
    // The card fails in the middle, is taken out, or is not there at all.
    b.card.readError = 50000; CHECK(b.get(ReadWant::File, name).end == ReadEnd::Card); b.card.readError = SIZE_MAX; b.now += 40000; b.turns(3);
    CHECK(b.r.ask(ReadWant::File, name.c_str(), 0)); b.turns(2); b.card.present = false; b.now += 20000; b.turns(2);
    { const char *d; size_t n; int blocks = 0; ReadNext x; while ((x = b.r.next(d, n)) == ReadNext::Block) { b.r.release(); ++blocks; } CHECK(x == ReadNext::End && b.r.ended() == ReadEnd::Card && blocks == 2); b.r.close(); }
    for (ReadWant want : {ReadWant::List, ReadWant::File, ReadWant::Copied}) CHECK(b.get(want, name, 1).end == ReadEnd::Card);
    b.card.present = true; b.now += 40000; b.turns(3); CHECK(b.get(ReadWant::File, name).text.size() == 200000);
    b.card.failList = true; CHECK(b.get(ReadWant::List).end == ReadEnd::Card); b.card.failList = false;
    CHECK(!b.card.misuse); LogWriter none; CHECK(!none.reader.ask(ReadWant::List, "", 0)); // no memory for it
}

static void marks() {
    Bench b; b.card.files["/LOG/LOG00001.csv"] = "12345"; b.card.files["/LOG/LOG00002.csv"] = "123456"; b.turns(2);
    CHECK(b.get(ReadWant::Copied, "LOG/LOG00001.csv", 4).end == ReadEnd::Size && b.card.files.count("/LOG/COPIED.TXT") == 0);
    CHECK(b.get(ReadWant::Copied, "LOG/LOG00003.csv", 4).end == ReadEnd::NotFound);
    for (int i = 0; i < 3; ++i) CHECK(b.get(ReadWant::Copied, "LOG/LOG00001.csv", 5).end == ReadEnd::Done);
    CHECK(b.card.files["/LOG/COPIED.TXT"] == "LOG/LOG00001.csv 5\n");   // once
    CHECK(b.get(ReadWant::List).text.find("\"bytes\":5,\"busy\":false,\"copied\":true") != std::string::npos);
    b.card.files["/LOG/LOG00001.csv"] = "another log"; CHECK(b.get(ReadWant::List).text.find("\"copied\":true") == std::string::npos); // the name came again
    b.writer.startFiles(SdFiles::Logs, nullptr); b.turns(10); SdFileTotals all = b.writer.totals[0]; CHECK(all.files == 2 && all.newFiles == 2 && all.newKilobytes == 1);
    b.get(ReadWant::Copied, "LOG/LOG00002.csv", 6); b.writer.startFiles(SdFiles::Logs, nullptr); b.turns(10); CHECK(b.writer.totals[0].newFiles == 1 && b.writer.totals[0].files == 2);
    b.card.failAppend = true; CHECK(b.get(ReadWant::Copied, "LOG/LOG00001.csv", 11).end == ReadEnd::Card); CHECK(!b.card.misuse);
}

static void the_copied_file() { // whatever is in it
    std::vector<CopiedList::Entry> memory(CopiedList::ENTRIES); CopiedList list; list.begin(memory.data());
    const std::string text = "LOG/LOG00001.csv 5\r\n\nLOG/LOG00002.csv\nLOG/LOG00003.csv 12x\n 7\nLOG/LOG00004.csv \n" + std::string(500, 'a') + " 1\nSHOT/x.bmp 99999999999\nLOG/LOG00005.csv 1";
    for (size_t part : {1, 7, 1000}) {
        list.clear(); for (size_t i = 0; i < text.size(); i += part) list.read(text.data() + i, std::min(part, text.size() - i));
        CHECK(list.has("LOG/LOG00001.csv", 5) && list.has("SHOT/x.bmp", 99999999999ULL) && !list.has("LOG/LOG00001.csv", 6));
        CHECK(!list.has("LOG/LOG00002.csv", 0) && !list.has("LOG/LOG00003.csv", 12) && !list.has("LOG/LOG00004.csv", 0) && !list.has("LOG/LOG00005.csv", 1)); // the last line was cut by a power loss
    }
    for (uint64_t i = 0; i < CopiedList::ENTRIES; ++i) list.add("LOG/LOG00009.csv", i + 10);
    CHECK(!list.has("LOG/LOG00001.csv", 5) && list.has("LOG/LOG00009.csv", 10)); list.add("LOG/LOG00009.csv", 5000); CHECK(!list.has("LOG/LOG00009.csv", 10) && list.has("LOG/LOG00009.csv", 5000));
    CopiedList none; none.add("LOG/LOG00001.csv", 1); CHECK(!none.has("LOG/LOG00001.csv", 1));
}

static void only_copied_logs_are_deleted() {
    Bench b; for (int i = 10; i < 30; ++i) { b.card.files["/LOG/202601" + std::to_string(i) + "_120000.csv"] = "v\n"; b.card.files["/LOG/202601" + std::to_string(i) + "_120000_EV.csv"] = "v\n"; }
    for (int i = 1; i <= 40; ++i) { char n[40]; snprintf(n, sizeof(n), "/LOG/LOG%05d.csv", i); b.card.files[n] = "v\n"; }
    b.card.files["/LOG/COPIED.TXT"] = "LOG/20260110_120000.csv 2\nLOG/20260110_120000_EV.csv 2\nLOG/20260111_120000.csv 3\nLOG/20260129_120000.csv 2\nLOG/LOG00001.csv 2\nLOG/LOG00040.csv 2\n";
    const size_t before = b.card.files.size(); b.writer.setClock(day(2026, 12, 16), true, b.now); b.turns(300);
    CHECK(b.card.files.count("/LOG/20260110_120000.csv") == 0 && b.card.files.count("/LOG/20260110_120000_EV.csv") == 0 && b.card.files.count("/LOG/LOG00001.csv") == 0); // old and copied
    CHECK(b.card.files.count("/LOG/20260111_120000.csv") == 1);  // copied with another size
    CHECK(b.card.files.count("/LOG/20260129_120000.csv") == 1 && b.card.files.count("/LOG/LOG00040.csv") == 1); // copied, but among the last ones
    CHECK(b.card.files.size() == before - 3 && b.card.removes == 3 && !b.card.misuse);
    // The file being sent is not deleted under the reader.
    Bench c; for (int i = 1; i <= 40; ++i) { char n[40]; snprintf(n, sizeof(n), "/LOG/LOG%05d.csv", i); c.card.files[n] = content(50000); } c.card.allCopied = true; c.turns(2);
    CHECK(c.r.ask(ReadWant::File, "LOG/LOG00001.csv", 0)); c.turns(2); c.writer.setClock(day(2026, 12, 16), true, c.now); c.turns(300);
    CHECK(c.card.files.count("/LOG/LOG00001.csv") == 1 && c.card.files.count("/LOG/LOG00002.csv") == 0 && !c.card.misuse);
}

static void two_tasks() { // the real way: the network task and the card task at the same time
    Bench b; const std::string whole = content(3000000); b.card.files["/LOG/LOG00001.csv"] = whole; std::atomic<bool> stop{false};
    std::thread task([&]() { uint32_t t = 0; while (!stop) { b.writer.poll(++t); std::this_thread::yield(); } });
    bool good = true; uint32_t seed = 1;
    for (int i = 0; i < 60; ++i) {
        while (!b.r.ask(i % 3 == 2 ? ReadWant::List : ReadWant::File, "LOG/LOG00001.csv", 0)) std::this_thread::yield();
        seed = seed * 1103515245u + 12345u; const size_t leave = i % 2 ? seed >> 10 : SIZE_MAX; std::string text; const char *d; size_t n; ReadNext x;
        while ((x = b.r.next(d, n)) != ReadNext::End && text.size() < leave) if (x == ReadNext::Block) { text.append(d, n); b.r.release(); } else std::this_thread::yield();
        if (i % 3 != 2) good = good && whole.compare(0, text.size(), text) == 0 && (leave != SIZE_MAX || text.size() == whole.size());
        b.r.close();
    }
    stop = true; task.join(); CHECK(good && !b.card.misuse);
}

int main() {
    the_list(); a_file(); while_writing(); given_up_and_broken(); marks(); the_copied_file(); only_copied_logs_are_deleted(); two_tasks();
    printf("log_reader: %d checks, %d failures\n", checks, failures); return failures != 0;
}
