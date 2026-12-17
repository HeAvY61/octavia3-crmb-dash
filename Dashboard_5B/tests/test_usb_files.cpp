// PC test: g++ -std=c++17 -Wall -Wextra -pthread tests/test_usb_files.cpp src/log_format.cpp src/obd_extra.cpp src/can_capture.cpp src/screen_shot.cpp -o test_usb_files
// Not compiled by Arduino. The files of the card over the USB cable, through the real LogWriter
// and a simulated card and port.
#include "../src/sd_logger.cpp"
#include "../src/usb_files.h"
#include <cstdio>
#include <string>
#include <vector>
#include "fakes/fake_card.h"

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

struct Port final : CapturePort {
    bool plugged = true; size_t space = 4096; std::string out;
    bool connected() override { return plugged; }
    size_t room() override { return space; }
    size_t write(const char *d, size_t n) override { if (n > space) ++failures; out.append(d, n); space -= n; return n; }
};
static bool off = true; static int wakes = 0;
static std::string decode(const std::string &text) {
    std::string out; uint32_t bits = 0; int have = 0;
    for (const char c : text) {
        if (c == '=') break;
        const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (v < 0) { ++failures; return out; }
        bits = bits << 6 | static_cast<uint32_t>(v); have += 6;
        if (have >= 8) { have -= 8; out += static_cast<char>(bits >> have & 255); }
    }
    return out;
}
struct Bench {
    FakeCard card; LogWriter writer; Port port; UsbFiles usb; uint32_t now = 0;
    std::vector<char> rows = std::vector<char>(16384), events = std::vector<char>(16384), blocks = std::vector<char>(LogReader::MEMORY_BYTES);
    std::vector<CopiedList::Entry> copied = std::vector<CopiedList::Entry>(CopiedList::ENTRIES);
    Bench() {
        off = true; wakes = 0; writer.begin(card, rows.data(), events.data(), 16384); writer.setReader(blocks.data(), copied.data()); writer.setBuildDate("Dec  1 2026");
        usb.begin(writer.reader, []() -> bool { return off; }, [] { ++wakes; });
    }
    void turns(int n = 1) { for (int i = 0; i < n; ++i) { now += 10; writer.poll(now); } }
    void tell(const std::string &line) { for (const char c : line + "\n") usb.feed(c, now); }
    // What came back, checked line by line. end: "END,bytes", "NO,word" or empty when it did not end.
    struct Got { std::string text, end; uint64_t next = 0; size_t lines = 0; };
    Got take(const std::string &tag, uint64_t from = 0, int most = 5000) {
        Got got; got.next = from; std::string all;
        for (int i = 0; i < most && usb.busy(); ++i) { port.space = 4096; usb.poll(port, now); turns(); }
        all.swap(port.out);
        for (size_t at = 0; at < all.size();) {
            const size_t stop = all.find('\n', at); if (stop == std::string::npos) { ++failures; break; }
            const std::string line = all.substr(at, stop - at); at = stop + 1; ++got.lines;
            CHECK(line.size() + 2 <= CAPTURE_LINE_SIZE);
            const size_t star = line.rfind('*'); char crc[8];
            snprintf(crc, sizeof(crc), "%04X", static_cast<unsigned>(captureCrc(line.data() + 1, star - 1)));
            CHECK(line.rfind("$L," + tag + ",", 0) == 0 && line.substr(star + 1) == crc && got.end.empty());
            const std::string body = line.substr(6, star - 6);
            if (body.rfind("END,", 0) == 0 || body.rfind("NO,", 0) == 0) { got.end = body; continue; }
            const size_t comma = body.find(',');
            CHECK(strtoull(body.c_str(), nullptr, 16) == got.next);
            const std::string data = decode(body.substr(comma + 1)); got.text += data; got.next += data.size();
        }
        return got;
    }
    Got ask(const std::string &line, uint64_t from = 0) { tell(line); return take(line.substr(5, 2), from); }
};
static std::string content(size_t size) { std::string s(size, ' '); for (size_t i = 0; i < size; ++i) s[i] = static_cast<char>(i * 2654435761u >> 24); return s; }
static const std::string LOG = "LOG/20261216_115000.csv";

static void list_and_files() {
    Bench b; const std::string whole = content(100000); b.card.files["/" + LOG] = whole; b.card.files["/LOG/LOG00001.csv"] = ""; b.card.files["/LOG/notes.txt"] = "mine"; b.turns(2);
    const Bench::Got list = b.ask("LIST 0A");
    CHECK(list.end == "END," + std::to_string(list.text.size()) && list.text.find("\"name\":\"" + LOG + "\",\"kind\":\"log\",\"bytes\":100000,\"busy\":false,\"copied\":false") != std::string::npos && list.text.find("notes") == std::string::npos);
    Bench::Got got = b.ask("READ 1B " + LOG + " 0"); CHECK(got.text == whole && got.end == "END,100000" && wakes > 0);
    got = b.ask("READ FF " + LOG + " 70001", 70001); CHECK(got.text == whole.substr(70001) && got.end == "END,100000");
    got = b.ask("READ 01 " + LOG + " 100000", 100000); CHECK(got.text.empty() && got.end == "END,100000");
    CHECK(b.ask("READ 02 " + LOG + " 100001").end == "NO,size" && b.ask("READ 02 LOG/LOG00001.csv 0").end == "END,0");
    CHECK(b.ask("READ 02 LOG/notes.txt 0").end == "NO,file" && b.ask("READ 02 LOG/../secret.csv 0").end == "NO,file" && b.ask("READ 02 LOG/20261216_115001.csv 0").end == "NO,file");
    CHECK(b.ask("DONE 03 " + LOG + " 99999").end == "NO,size" && b.ask("LIST 04").text.find("\"copied\":true") == std::string::npos);
    CHECK(b.ask("DONE 03 " + LOG + " 100000").end == "END,0" && b.ask("LIST 04").text.find("\"bytes\":100000,\"busy\":false,\"copied\":true") != std::string::npos);
    CHECK(b.card.files["/" + LOG] == whole && b.card.files.count("/LOG/notes.txt") == 1 && !b.card.misuse && !b.writer.reader.claimed());
}

static void only_these_commands() {
    Bench b; b.card.files["/" + LOG] = "x"; b.turns(2); const auto files = b.card.files;
    for (const std::string &bad : std::vector<std::string>{"", " ", "LIST", "LIST 1", "LIST 123", "LIST 1g", "LIST ab", "LIST 01 x", "list 01", " LIST 01", "LIST  01", "READ 01", "READ 01 " + LOG, "READ 01 " + LOG + " -1",
             "READ 01 " + LOG + " 0x1", "READ 01 " + LOG + " 99999999999", "READ 01 " + LOG + " 0 0", "READ 01  0", "DELETE 01 " + LOG + " 1", "DEL 01 " + LOG + " 1", "SHOT", "REBOOT", "22 F4 0C", "READ 01 LOG/" + std::string(200, 'a') + " 0",
             "LIST 01" + std::string(300, ' '), std::string("LIST\t01")}) {
        b.tell(bad); CHECK(!b.usb.busy()); b.usb.poll(b.port, b.now); CHECK(b.port.out.empty());
    }
    CHECK(b.card.files == files && b.ask("LIST 01").end.rfind("END,", 0) == 0); // after a long line, the next one is good
    for (const char c : std::string("LIST 02\r\n")) b.usb.feed(c, b.now);
    CHECK(b.take("02").end.rfind("END,", 0) == 0);
    for (int i = 0; i < 1000; ++i) b.usb.poll(b.port, b.now += 10);
    CHECK(b.port.out.empty()); // nothing by itself
}

static void engine_and_network() {
    Bench b; const std::string whole = content(200000); b.card.files["/" + LOG] = whole; b.turns(2);
    off = false; CHECK(b.ask("READ 01 " + LOG + " 0").end == "NO,engine" && b.ask("LIST 01").end.rfind("END,", 0) == 0); off = true;
    b.tell("READ 02 " + LOG + " 0"); for (int i = 0; i < 4; ++i) { b.port.space = 4096; b.usb.poll(b.port, b.now); b.turns(); }
    off = false; Bench::Got got = b.take("02"); CHECK(got.end == "NO,engine" && !got.text.empty() && whole.rfind(got.text, 0) == 0 && b.card.reading.empty()); off = true;
    // The network has the files: the cable waits a little, then says so.
    CHECK(b.writer.reader.claim()); got = b.ask("LIST 03"); CHECK(got.end == "NO,taken" && b.writer.reader.claimed());
    b.tell("LIST 04"); b.usb.poll(b.port, b.now); b.writer.reader.leave(); CHECK(b.take("04").end.rfind("END,", 0) == 0);
    // And the reverse.
    b.tell("READ 05 " + LOG + " 0"); b.usb.poll(b.port, b.now); CHECK(!b.writer.reader.claim()); b.tell("STOP"); CHECK(!b.usb.busy() && b.writer.reader.claim()); b.writer.reader.leave();
    b.turns(2); b.port.out.clear(); CHECK(b.card.reading.empty());
    UsbFiles none; Port p; for (const char c : std::string("LIST 01\n")) none.feed(c, 0);
    none.poll(p, 0); CHECK(p.out.rfind("$L,01,NO,card*", 0) == 0 && !none.busy()); // before setup() has finished
}

static void a_pc_that_stops() {
    Bench b; const std::string whole = content(200000); b.card.files["/" + LOG] = whole; b.turns(2);
    b.tell("READ 01 " + LOG + " 0"); for (int i = 0; i < 5; ++i) { b.port.space = 4096; b.usb.poll(b.port, b.now); b.turns(); }
    const size_t before = b.port.out.size(); CHECK(before > 0);
    // No room, or not even the cable: after PC_WAIT_MS the card is free again.
    b.port.space = CAPTURE_LINE_SIZE - 1; const uint32_t since = b.now; while (b.usb.busy() && b.now - since < 60000) { b.usb.poll(b.port, b.now); b.turns(); }
    CHECK(b.now - since <= UsbFiles::PC_WAIT_MS + 20 && b.port.out.size() == before && !b.writer.reader.claimed()); b.port.out.clear(); b.turns(2); CHECK(b.card.reading.empty());
    b.port.space = 4096; b.port.plugged = false; b.tell("LIST 02"); for (int i = 0; i < 600; ++i) { b.usb.poll(b.port, b.now); b.turns(); } CHECK(!b.usb.busy() && b.port.out.empty()); b.port.plugged = true;
    // Another question in the middle of a file: only its answer comes from here on.
    b.tell("READ 03 " + LOG + " 0"); for (int i = 0; i < 5; ++i) { b.port.space = 4096; b.usb.poll(b.port, b.now); b.turns(); } b.port.out.clear();
    const Bench::Got got = b.ask("READ 04 " + LOG + " 1000", 1000); CHECK(got.text == whole.substr(1000) && got.end == "END,200000");
    // A card that is taken out.
    b.tell("READ 05 " + LOG + " 0"); for (int i = 0; i < 5; ++i) { b.port.space = 4096; b.usb.poll(b.port, b.now); b.turns(); } b.card.present = false; CHECK(b.take("05").end == "NO,card");
}

static int64_t clockUs = 1;
static void the_capture_goes_first() {
    Bench b; b.card.files["/" + LOG] = content(60000); b.turns(2);
    std::vector<CaptureCell> one(1024), two(1024); std::vector<char> text(4096); CanCapture c; UsbWriter w;
    c.begin(one.data(), two.data(), 1024, text.data(), text.size(), [] { return clockUs++; });
    c.text("$L,01,END,5*0000"); b.tell("READ 01 " + LOG + " 0"); uint32_t frames = 0; const uint8_t d[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    for (int i = 0; i < 4000 && b.usb.busy(); ++i) { // a slow port with a lot of frames
        c.received(0x7E8, false, false, d, 8); ++frames; b.port.space = b.port.space + 700 > 4096 ? 4096 : b.port.space + 700;
        w.poll(c, b.port, b.now); b.usb.poll(b.port, b.now); b.turns();
    }
    for (int i = 0; i < 20; ++i) { b.port.space = 4096; w.poll(c, b.port, b.now); }
    size_t seen = 0, data = 0; CHECK(b.port.out.rfind("_L,01,END,5*0000\n", 0) == 0); // a text cannot look like an answer
    for (size_t at = 0; at < b.port.out.size(); at = b.port.out.find('\n', at) + 1) { if (b.port.out.compare(at, 3, "$F,") == 0) ++seen; if (b.port.out.compare(at, 3, "$L,") == 0) ++data; }
    CHECK(seen == frames && c.counters.usbDropped == 0 && !b.usb.busy() && data == 3 * 93 + 62 + 1);
}

int main() {
    list_and_files(); only_these_commands(); engine_and_network(); a_pc_that_stops(); the_capture_goes_first();
    printf("usb_files: %d checks, %d failures\n", checks, failures); return failures != 0;
}
