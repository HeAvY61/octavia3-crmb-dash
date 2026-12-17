// PC test: g++ -std=c++17 -Wall -Wextra -pthread tests/test_can_capture.cpp src/can_capture.cpp -o test_capture
// Not compiled by Arduino. The golden lines are those of pc_app/docs/FORMAT_EN.md, section 4.
#include "../src/can_capture.h"
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static int64_t nowUs = 0;
static int64_t testClock() { return nowUs; }

struct Rig { // a capture with its own memory
    std::vector<CaptureCell> usb, card, live; std::vector<char> text; std::unique_ptr<CanCapture> c{new CanCapture};
    explicit Rig(uint32_t cells = 1024, size_t textSize = 4096, uint32_t liveCells = 256) : usb(cells), card(cells), live(liveCells), text(textSize) {
        c->begin(usb.data(), card.data(), cells, text.data(), textSize, testClock); c->beginLive(live.data(), liveCells);
    }
};
static std::string next(CaptureRing &ring) {
    char line[CAPTURE_LINE_SIZE]; const size_t n = ring.peek(line); if (n > 0) ring.pop(); return std::string(line, n);
}
static void rx(CanCapture &c, uint32_t id, std::vector<uint8_t> d, bool ext = false) {
    c.received(id, ext, false, d.data(), static_cast<uint8_t>(d.size()));
}
static std::string body(const std::string &line) { // the data field
    const size_t end = line.find('*'), at = line.rfind(',', end); return line.substr(at + 1, end - at - 1);
}

static void golden_lines() { // through the whole path: producer, ring, formatter
    CHECK(captureCrc("123456789", 9) == 0x29B1);
    Rig r; CanCapture &c = *r.c;
    nowUs = 0x493E0; c.marker("START,fmt=1;fw=V12.4;boot=3FA2910C;reset=POWERON");
    nowUs = 0x7A120; c.marker("MODE,mode=NORMAL;bitrate=500000");
    const uint8_t ask[8] = {3, 0x22, 0xF4, 0x0C, 0x55, 0x55, 0x55, 0x55};
    nowUs = 0x1E8480; c.sent(0x7E0, false, ask, 8);
    nowUs = 0x1EAB90; rx(c, 0x7E8, {5, 0x62, 0xF4, 0x0C, 0x0C, 0x0A, 0x55, 0x55});
    nowUs = 0x1F0000; rx(c, 0x7E8, {5, 0x67, 3, 1, 2, 3, 4, 5});
    nowUs = 0x1F1000; c.received(0x123, false, true, nullptr, 8);
    nowUs = 0x1F2000; c.received(0x7DF, false, false, nullptr, 0);
    nowUs = 0x1F3000; rx(c, 0x17F00010, {0x20, 0x10, 0, 0, 0, 0, 0, 0}, true);
    nowUs = 0x2DC6C0; c.marker("STAT,rx=5;tx=1;twai_lost=0;usb_drop=0;sd_drop=0;bus_err=0;usb_max=1;sd_max=1");
    nowUs = 0x4C4B40; c.marker("INFO,fmt=1;fw=V12.4;boot=3FA2910C;mode=NORMAL;rtc=2026-12-15T10:20:30;rtc_ok=1");
    const char *const expected[] = {
        "$M,0,493E0,START,fmt=1;fw=V12.4;boot=3FA2910C;reset=POWERON*E228\n",
        "$M,1,7A120,MODE,mode=NORMAL;bitrate=500000*32D6\n",
        "$F,2,1E8480,T,7E0,8,0322F40C55555555*C1FE\n",
        "$F,3,1EAB90,R,7E8,8,0562F40C0C0A5555*CACB\n",
        "$F,4,1F0000,R,7E8,8,056703XXXXXXXXXX*4E78\n",
        "$F,5,1F1000,Rr,123,8,*25A7\n",
        "$F,6,1F2000,R,7DF,0,*5D4B\n",
        "$F,7,1F3000,R,17F00010,8,2010000000000000*A84C\n",
        "$M,8,2DC6C0,STAT,rx=5;tx=1;twai_lost=0;usb_drop=0;sd_drop=0;bus_err=0;usb_max=1;sd_max=1*6CEC\n",
        "$M,9,4C4B40,INFO,fmt=1;fw=V12.4;boot=3FA2910C;mode=NORMAL;rtc=2026-12-15T10:20:30;rtc_ok=1*4DC2\n"};
    CHECK(c.usb().atMarker("START,"));
    CHECK(!c.usb().atMarker("INFO,"));
    for (const char *line : expected) CHECK(next(c.usb()) == line);
    CHECK(c.usb().empty() && !c.usb().atMarker("INFO,"));
    // The longest records respect the limits of the format.
    nowUs = INT64_MAX; c.marker("%s", std::string(500, 'A').c_str()); CHECK(next(c.usb()).size() <= 258);
}

static void masking() {
    Rig r; CanCapture &c = *r.c;
    const auto got = [&](uint32_t id, std::vector<uint8_t> d, bool ext = false) { rx(c, id, d, ext); return body(next(c.usb())); };
    for (bool ext : {false, true}) {
        const uint32_t a = ext ? 0x18DAF110 : 0x7E8, b = ext ? 0x18DAF111 : 0x7E9;
        for (int s : {0x27, 0x67, 0x29, 0x69}) {
            char head[4]; snprintf(head, sizeof(head), "%02X", static_cast<unsigned>(s) & 0xFF);
            const uint8_t sid = static_cast<uint8_t>(s);
            CHECK(got(a, {4, sid, 1, 9, 9, 9, 9, 9}, ext) == std::string("04") + head + "01XXXXXXXXXX");
            CHECK(got(a, {0x10, 12, sid, 1, 9, 9, 9, 9}, ext) == std::string("100C") + head + "01XXXXXXXX");
            CHECK(got(b, {0x21, 1, 2, 3, 4, 5, 6, 7}, ext) == "2101020304050607"); // another identifier
            CHECK(got(a, {0x21, 9, 9, 9, 9, 9, 9, 9}, ext) == "21XXXXXXXXXXXXXX");
            CHECK(got(a, {0x30, 0, 0}, ext) == "300000"); // flow control does not end the message
            CHECK(got(a, {0x22, 9, 9}, ext) == "22XXXX");
            CHECK(got(a, {3, 0x41, 5, 100}, ext) == "03410564"); // ends it
            CHECK(got(a, {0x23, 9, 9}, ext) == "230909");
            got(a, {0x10, 12, sid, 1, 9, 9, 9, 9}, ext);
            CHECK(got(a, {0x10, 20, 0x62, 0x67, 0x27, 1, 2, 3}, ext) == "1014626727010203"); // a new long message
            CHECK(got(a, {0x21, 7}, ext) == "2107");
        }
        CHECK(got(a, {3, 0x7F, 0x27, 0x35}, ext) == "037F2735"); // a refusal is not secret
    }
    // V13.9: the VIN, asked by us or by another tester, is never in the frames of a capture.
    CHECK(got(0x7E8, {0x10, 0x14, 0x49, 0x02, 0x01, 'T', 'M', 'B'}) == "1014490201XXXXXX");
    CHECK(got(0x7E8, {0x21, 'Z', 'Z', 'Z', 'N', 'E', 'Z', 'G'}) == "21XXXXXXXXXXXXXX");
    CHECK(got(0x7E8, {0x22, '0', '0', '0', '0', '0', '0', '0'}) == "22XXXXXXXXXXXXXX");
    CHECK(got(0x7E8, {4, 0x41, 0x0C, 0x0C, 0x80}) == "04410C0C80");
    CHECK(got(0x7E8, {0x10, 0x14, 0x62, 0xF1, 0x90, 'T', 'M', 'B'}) == "101462F190XXXXXX");
    CHECK(got(0x7E8, {0x21, 'Z', 'Z', 'Z', 'N', 'E', 'Z', 'G'}) == "21XXXXXXXXXXXXXX");
    CHECK(got(0x7E8, {0x10, 0x0E, 0x62, 0xF1, 0x87, 0x30, 0x34, 0x4C}) == "100E62F18730344C"); // a part number is not hidden
    CHECK(got(0x7E8, {0x21, '9', '0', '6'}) == "21393036");
    CHECK(got(0x7E8, {7, 0x62, 0xF1, 0xAD, 'C', 'R', 'M', 'B'}) == "0762F1AD43524D42");                       // nor the engine code
    CHECK(got(0x7DF, {2, 0x09, 0x02}) == "020902");
    // The two directions are separate.
    rx(c, 0x7E0, {0x10, 12, 0x27, 4, 9, 9, 9, 9}); next(c.usb());
    const uint8_t mine[3] = {0x21, 1, 2}; c.sent(0x7E0, false, mine, 3); CHECK(body(next(c.usb())) == "210102");
    CHECK(got(0x7E0, {0x21, 9}) == "21XX");
    // More open messages than slots: hides too much, never too little.
    for (uint32_t i = 0; i < 40; ++i) got(0x10000 + i, {0x10, 12, 0x67, 1, 9, 9, 9, 9}, true);
    for (uint32_t i = 0; i < 40; ++i) CHECK(got(0x10000 + i, {0x21, 9, 9}, true) == "21XXXX");
    // Nothing secret stays in memory.
    Rig q(64); rx(*q.c, 0x7E8, {6, 0x67, 1, 0xA5, 0xA5, 0xA5, 0xA5, 0xA5});
    for (uint8_t v : q.usb[0].data) CHECK(v != 0xA5);
}

static void overflow_and_wrap() {
    Rig r(16); CanCapture &c = *r.c; c.setCard(true);
    rx(c, 0x100, {1}); CHECK(c.card().empty()); // the card copy starts with INFO
    c.marker("INFO,x=1"); CHECK(c.card().atMarker("INFO,")); next(c.card()); next(c.usb()); next(c.usb());
    unsigned sequence = 2;
    for (int round = 0; round < 50; ++round) {
        for (int i = 0; i < 5; ++i) rx(c, 0x100, {1, 2, 3});
        c.marker("INFO,fmt=1;fw=V12.4;boot=3FA2910C;mode=NORMAL;rtc=2026-12-15T10:20:30;rtc_ok=%d", round % 2);
        for (int i = 0; i < 6; ++i) {
            char start[24]; snprintf(start, sizeof(start), "$%c,%X,", i == 5 ? 'M' : 'F', sequence++);
            const std::string line = next(c.usb()); CHECK(line.rfind(start, 0) == 0); CHECK(next(c.card()) == line);
        }
    }
    CHECK(c.counters.usbDropped == 0 && c.counters.cardDropped == 0);
    for (int i = 0; i < 20; ++i) rx(c, 0x200, {static_cast<uint8_t>(0x30 + i)});
    CHECK(c.counters.usbDropped == 4 && c.counters.cardDropped == 4 && c.usb().maxPercent() == 100);
    CHECK(body(next(c.usb())) == "30"); // the new records are dropped, not the old ones
    CHECK(c.card().clear() == 16); // the other path is not affected
    for (int i = 1; i < 16; ++i) next(c.usb());
    CHECK(c.usb().empty());
    rx(c, 0x200, {1}); char gap[24]; snprintf(gap, sizeof(gap), "$F,%X,", sequence + 20);
    CHECK(next(c.usb()).rfind(gap, 0) == 0); // the loss is a gap in seq
    next(c.card()); c.setCard(false); rx(c, 0x200, {1}); CHECK(c.card().empty());
    CHECK(c.counters.cardDropped == 4); // capture off is not a loss
}

struct Port final : CapturePort {
    bool plugged = true; size_t space = 4096, most = SIZE_MAX; std::string out;
    bool connected() override { return plugged; }
    size_t room() override { return space; }
    size_t write(const char *d, size_t n) override {
        if (n > space) ++failures;
        if (n > most) n = most;
        out.append(d, n); space -= n; return n;
    }
};

static void usb_writer() {
    Rig r; CanCapture &c = *r.c; UsbWriter w; Port p; nowUs = 1;
    const auto whole = [&] { return p.out.empty() || p.out.back() == '\n'; };
    for (int i = 0; i < 300; ++i) rx(c, 0x7E8, {1, 2, 3, 4, 5, 6, 7, 8});
    c.text("salut"); p.space = 300;
    uint32_t t = 10;
    CHECK(w.poll(c, p, t)); CHECK(p.out.rfind("salut\n$F,0,", 0) == 0); CHECK(whole());
    for (; t < 1000; ++t) { p.space += 100; w.poll(c, p, t); CHECK(whole()); }
    CHECK(c.usb().empty() && c.counters.usbDropped == 0 && w.flowing());
    // Port closed on the PC: no room. Nothing is written; after 2 s the old records go.
    p.space = 0; const size_t before = p.out.size();
    for (int i = 0; i < 100; ++i) rx(c, 0x7E8, {1});
    for (; t < 2900; ++t) CHECK(!w.poll(c, p, t));
    CHECK(c.counters.usbDropped == 0);
    for (; t < 3100; ++t) w.poll(c, p, t);
    CHECK(c.counters.usbDropped == 100 && c.usb().empty() && p.out.size() == before && !w.flowing());
    rx(c, 0x7E8, {2}); p.space = 4096; CHECK(w.poll(c, p, t)); CHECK(p.out.find("$F,190,") != std::string::npos);
    // Cable out: the same, without asking for room.
    p.plugged = false; rx(c, 0x7E8, {3});
    for (const uint32_t end = t + 2100; t < end; ++t) w.poll(c, p, t);
    CHECK(c.counters.usbDropped == 101 && !w.connected());
    // A long quiet time is not a stall: the first record after it is kept.
    p.plugged = true; for (const uint32_t end = t + 9000; t < end; ++t) w.poll(c, p, t);
    p.space = 0; rx(c, 0x7E8, {4}); w.poll(c, p, t); CHECK(!c.usb().empty());
    p.space = 4096; w.poll(c, p, t + 1); CHECK(c.usb().empty() && c.counters.usbDropped == 101);
    // A short write is counted, without the text lines.
    c.text("x"); for (int i = 0; i < 4; ++i) rx(c, 0x7E8, {5});
    p.most = 40; w.poll(c, p, t + 2); CHECK(c.counters.usbDropped == 104);
}

static void text_lines() {
    Rig r(64, 64); CanCapture &c = *r.c; char line[CAPTURE_TEXT_SIZE];
    const auto is = [&](const char *expected) { const size_t n = c.nextText(line); return std::string(line, n) == expected; };
    c.text("unu\n"); c.text("doi\r\n"); c.text(""); CHECK(is("unu\n") && is("doi\n") && is("\n") && is(""));
    c.text("#PC,x $F,1 $M,2 a\nb"); CHECK(is("_PC,x _F,1 _M,2 a b\n"));
    const std::string huge(1000, 'x'); c.text(huge.c_str()); CHECK(c.counters.textDropped == 1 && is(""));
    for (int i = 0; i < 100; ++i) { c.text("linie de proba"); CHECK(is("linie de proba\n")); }
    Rig big; big.c->text(huge.c_str());
    CHECK(big.c->nextText(line) == CAPTURE_TEXT_SIZE - 1 && line[CAPTURE_TEXT_SIZE - 2] == '\n');
}

static void two_producers() { // order and integrity with real threads
    Rig r(4096); CanCapture &c = *r.c; c.setCard(true);
    static std::atomic<int64_t> ticks{0}; std::atomic<int> running{2};
    c.begin(r.usb.data(), r.card.data(), 4096, r.text.data(), r.text.size(), []() -> int64_t { return ++ticks; }); c.marker("INFO,x=1"); next(c.usb());
    std::thread a([&] { for (int i = 0; i < 200000; ++i) rx(c, 0x7E8, {1, 2}); --running; });
    std::thread b([&] {
        const uint8_t d[2] = {3, 4};
        for (int i = 0; i < 100000; ++i) { if (i % 50) c.sent(0x7E0, false, d, 2); else c.stat(); }
        --running;
    });
    uint32_t records = 0; int64_t last = -1; bool good = true;
    while (running > 0 || !c.usb().empty()) {
        const std::string line = next(c.usb());
        if (line.empty()) continue;
        ++records;
        const int64_t sequence = std::stoll(line.substr(3), nullptr, 16);
        const size_t star = line.find('*');
        if (sequence <= last || captureCrc(line.data() + 1, star - 1) != std::stoul(line.substr(star + 1), nullptr, 16)) good = false;
        last = sequence;
    }
    a.join(); b.join();
    CHECK(good); CHECK(records + c.counters.usbDropped == 300000); CHECK(c.counters.cardDropped > 0);
}

static unsigned long field(const std::string &line, const char *key) {
    const size_t at = line.find(key); return at == std::string::npos ? 0 : std::strtoul(line.c_str() + at + strlen(key), nullptr, 10);
}
// The gateway repeats one frame because nobody acknowledges it; the card is too slow.
static void repeats() {
    Rig r(1024); CanCapture &c = *r.c; c.setCard(true); c.marker("INFO,fmt=1");
    const std::vector<uint8_t> a = {0x20, 0x10, 0, 0, 0, 0, 0, 0}, b = {0x20, 0x11, 0, 0, 0, 0, 0, 0};
    for (int i = 0; i < 400; ++i) { nowUs += 320; rx(c, 0x17F00010, a, true); }
    CHECK(c.counters.cardRepeated == 0); // under half: every frame is written
    int written = 0; while (!next(c.card()).empty()) ++written; CHECK(written == 401);
    // 3125 frames a second, 1900 written; a STAT each second
    uint32_t frames = 400, seen = 400, counted = 0, markers = 0, usb = 0; unsigned long last = 400; bool order = true, text = true; std::string line, full;
    const auto read = [&]() { // one record from the card
        line = next(c.card()); if (line.empty()) return false;
        const unsigned long seq = std::strtoul(line.c_str() + 3, nullptr, 16);
        if (line.find(",REPEAT,") != std::string::npos) {
            ++markers; const unsigned long n = field(line, ",n="), n2 = field(line, "n="), from = field(line, "from="); (void)n;
            counted += static_cast<uint32_t>(n2); text = text && n2 > 0 && from + n2 - 1 == seq && from == last + 1;
        } else { order = order && seq == last + 1; if (line[1] == 'F') ++seen; }
        last = seq; return true;
    };
    while (c.usb().peek(&full.assign(CAPTURE_LINE_SIZE, ' ')[0])) c.usb().pop();
    for (int second = 0; second < 60; ++second) {
        for (int i = 0; i < 3125; ++i) {
            nowUs += 320; rx(c, 0x17F00010, i == 1500 ? b : a, true); ++frames;
            if (!next(c.usb()).empty()) ++usb;
            if (i * 1900 / 3125 != (i + 1) * 1900 / 3125) read();
        }
        c.stat(); next(c.usb());
    }
    while (read()) {}
    CHECK(c.counters.cardDropped == 0 && c.counters.usbDropped == 0 && usb == 60 * 3125);
    CHECK(order && text && markers > 10 && counted > 0 && counted == c.counters.cardRepeated && seen + counted == frames);
    // Ends with the capture: the marker is already in the ring.
    for (int i = 0; i < 900; ++i) { rx(c, 0x17F00010, a, true); } c.setCard(false); CHECK(c.counters.cardDropped == 0);
    while (read()) {} CHECK(line.empty() && seen + c.counters.cardRepeated == frames + 900);
    // A full ring: what does not fit, marker included, is counted as lost. Different and masked frames are never merged.
    Rig q(64); CanCapture &d = *q.c; d.setCard(true); d.marker("INFO,fmt=1"); uint32_t kept = 0, rep = 0;
    for (uint32_t i = 0; i < 500; ++i) rx(d, 0x200, {static_cast<uint8_t>(i), static_cast<uint8_t>(i >> 8)});
    CHECK(d.counters.cardRepeated == 0); for (int i = 0; i < 100; ++i) rx(d, 0x300, {1}); d.setCard(false);
    while (!(line = next(d.card())).empty()) { if (line[1] == 'F') ++kept; else rep += static_cast<uint32_t>(field(line, "n=")); }
    CHECK(kept + rep + d.counters.cardDropped == 600 && rep == d.counters.cardRepeated);
    Rig m(64); CanCapture &e = *m.c; e.setCard(true); e.marker("INFO,fmt=1"); for (int i = 0; i < 100; ++i) rx(e, 0x7E8, {4, 0x67, 1, static_cast<uint8_t>(i), 0});
    e.setCard(false); CHECK(e.counters.cardRepeated == 0 && e.counters.cardDropped == 100 - 62);
    // The largest numbers still fit in a marker line.
    c.counters.received = c.counters.sent = c.counters.driverLost = c.counters.usbDropped = c.counters.cardDropped = c.counters.busErrors = c.counters.textDropped = c.counters.cardRepeated = c.counters.liveDropped = c.counters.liveRepeated = 4294967295u;
    while (!next(c.usb()).empty()) {} c.stat(); line = next(c.usb()); CHECK(field(line, "sd_rep=") == 4294967295u && field(line, "net_rep=") == 4294967295u && field(line, "net_drop=") == 4294967295u && line.find('*') == line.size() - 6);
}
// The copy for the network has its own ring and its own losses; USB and the card do not notice it.
static void live_copy() {
    Rig r(4096, 4096, 64); CanCapture &c = *r.c; std::string line;
    const auto fill = [&](uint32_t from, int n) { for (int i = 0; i < n; ++i) { nowUs += 100; rx(c, from + i, {static_cast<uint8_t>(i)}); } };
    fill(0x100, 5); CHECK(c.live().empty() && !c.liveOn());
    c.startLive(); CHECK(c.liveOn()); fill(0x100, 5); CHECK(c.live().empty()); // it starts with INFO
    c.marker("INFO,fmt=1"); fill(0x100, 3);
    CHECK(next(c.live()).find(",INFO,") != std::string::npos); CHECK(next(c.live()).find(",R,100,") != std::string::npos);
    fill(0x200, 100); // nobody reads: the new ones are lost and counted
    CHECK(c.counters.liveDropped == 100 + 2 - 64 && c.counters.usbDropped == 0 && c.counters.cardDropped == 0 && c.counters.liveRepeated == 0);
    c.stopLive(); CHECK(!c.liveOn()); fill(0x100, 3);
    c.startLive(); CHECK(c.live().empty()); // nothing old in a new stream
    c.marker("INFO,fmt=1"); next(c.live());
    for (int i = 0; i < 500; ++i) { nowUs += 320; rx(c, 0x17F00010, {0x20, 0x10}, true); }
    rx(c, 0x100, {1}); // half full, then one marker for all the others
    int frames = 0; uint32_t counted = 0; while (!(line = next(c.live())).empty()) { if (line[1] == 'F') ++frames; else counted += static_cast<uint32_t>(field(line, "n=")); }
    CHECK(frames == 32 + 1 && counted == 500 - 32 && c.counters.liveRepeated == counted && c.counters.liveDropped == 100 + 2 - 64);
    int usb = 0; while (!next(c.usb()).empty()) ++usb;
    CHECK(usb == 5 + 5 + 1 + 3 + 100 + 3 + 1 + 500 + 1 && c.card().empty());
    CanCapture without; without.begin(r.usb.data(), r.card.data(), 64, r.text.data(), 64, testClock); // no memory for it: live stays off
    without.startLive(); without.marker("INFO,fmt=1"); CHECK(!without.liveOn() && without.live().empty() && without.counters.liveDropped == 0);
}
static void usb_command() {
    const auto count = [](const char *text) { UsbCommand u; int n = 0; for (; *text; ++text) n += u.feed(*text); return n; };
    CHECK(count("SHOT\n") == 1 && count("SHOT\r\n") == 1 && count("SHOT\nSHOT\n") == 2 && count("\n\nSHOT\n") == 1);
    CHECK(count("SHOT") == 0 && count("SHOTS\n") == 0 && count("XSHOT\n") == 0 && count("SSHOT\n") == 0 && count("SHO\nT\n") == 0 && count("shot\n") == 0 && count("\n") == 0);
    CHECK(count("xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\nSHOT\n") == 1);
}

int main() {
    repeats(); live_copy(); usb_command(); nowUs = 0;
    golden_lines(); masking(); overflow_and_wrap(); usb_writer(); text_lines(); two_producers();
    printf("can_capture: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
