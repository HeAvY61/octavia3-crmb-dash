// PC test: g++ -std=c++17 -Wall -Wextra -pthread tests/test_api.cpp src/net/api.cpp src/net/access.cpp src/net/firmware_update.cpp src/net/sha256.cpp src/log_format.cpp src/obd_extra.cpp src/can_capture.cpp src/screen_shot.cpp -o test_api
// Not compiled by Arduino. Every request of pc_app/docs/NETWORK_EN.md, with the real card task
// and the real capture. "sleep" lets the rest of the board go on.
#include "../src/sd_logger.cpp"
#include "../src/net/api.h"
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
#include "fakes/fake_card.h"
#include "fakes/memory_http.h"

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

struct Memory final : FirmwareSlot {
    std::string data; bool starts = false;
    uint32_t room() override { return 0x300000; }
    char *hold(uint32_t bytes) override { data.assign(bytes, 0); return &data[0]; }
    bool install(uint32_t) override { return starts = true; }
    void letGo() override {}
};
static uint32_t nowMs = 0;
static int64_t clockUs() { return nowMs * 1000LL; }

struct Rig final : ApiBoard {
    FakeCard card; LogWriter writer; Access access; FirmwareUpdate update; Memory memory; CanCapture capture;
    std::vector<char> rows = std::vector<char>(16384), events = std::vector<char>(16384), blocks = std::vector<char>(LogReader::MEMORY_BYTES), text = std::vector<char>(4096);
    std::vector<CopiedList::Entry> copied = std::vector<CopiedList::Entry>(CopiedList::ENTRIES);
    std::vector<CaptureCell> usb = std::vector<CaptureCell>(1024), sd = std::vector<CaptureCell>(1024), net = std::vector<CaptureCell>(1024);
    Api api{access, update, writer.reader, capture, *this, "V13.6"};
    bool off = true, stop = false, allowed = true; int wakes = 0, restarts = 0; std::string saved; uint64_t count = 1000; uint8_t key[32];
    std::function<void()> meanwhile;
    Rig() {
        nowMs = 0; memset(key, 0x5A, 32); access.begin(0x1234ABCD, key); update.begin(memory, "V13.6", false);
        writer.begin(card, rows.data(), events.data(), 16384); writer.setReader(blocks.data(), copied.data()); writer.poll(1); writer.poll(2);
        capture.begin(usb.data(), sd.data(), 1024, text.data(), 4096, clockUs); capture.beginLive(net.data(), 1024);
    }
    void status(BoardStatus &s) override { s.uptimeS = 100; s.engineOff = off; s.rssi = -55; s.heapFree = 120000; s.card = "ready"; s.cardFreeMb = 28000; s.clock = "net"; snprintf(s.car, sizeof(s.car), "Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual"); }
    bool engineOff() override { return off; }
    uint32_t now() override { return nowMs; }
    void sleep(uint32_t ms) override { nowMs += ms; if (meanwhile) meanwhile(); writer.poll(nowMs); }
    void random(uint8_t *out, size_t size) override { memset(out, 0xC3, size); }
    void saveKey(const uint8_t (&k)[SHA256_BYTES]) override { saved.assign(reinterpret_cast<const char *>(k), 32); }
    void wakeCard() override { ++wakes; }
    void restart() override { ++restarts; }
    bool stopping() override { return stop; }
    bool liveAllowed() override { return allowed; }

    void sign(MemoryHttp &h, const std::string &digestOf) {
        uint8_t o[32]; char hex[SHA256_TEXT]; Sha256 s; s.update(digestOf.data(), digestOf.size()); s.finish(o); hexText(o, 32, hex);
        const std::string t = h.method_ + "\n" + h.target_ + "\n1234ABCD\n" + std::to_string(++count) + "\n" + hex;
        hmacSha256(key, 32, t.data(), t.size(), o); hexText(o, 32, hex); h.headers["X-Dash-Count"] = std::to_string(count); h.headers["X-Dash-Sign"] = hex;
    }
    void give(MemoryHttp &h) { const ApiJob job = api.handle(h); api.run(job, h); if (h.misuse || h.ends > 1) { ++failures; printf("FAIL bad answer to %s\n", h.target_.c_str()); } }
    MemoryHttp ask(const char *method, const std::string &target, const std::string &body = "") { MemoryHttp h(method, target, body); sign(h, body); give(h); return h; }
    MemoryHttp plain(const char *method, const std::string &target, const std::string &body = "") { MemoryHttp h(method, target, body); give(h); return h; }
};
static bool no(const MemoryHttp &h, int code, const char *word) { return h.code == code && h.answer == std::string("{\"error\":\"") + word + "\"}" && h.ends == 1; }
static std::string file(const std::string &blocks, bool &whole) { // what the PC does with the answer
    std::string out; whole = false;
    const auto number = [&](size_t at) { uint32_t v = 0; for (int i = 3; i >= 0; --i) v = v << 8 | static_cast<uint8_t>(blocks[at + static_cast<size_t>(i)]); return v; };
    for (size_t at = 0; at + 4 <= blocks.size();) {
        const uint32_t n = number(at); at += 4;
        if (n == 0) { whole = at + 4 == blocks.size() && number(at) == out.size(); return out; }
        if (n > 65536 || at + n + 4 > blocks.size()) return out;
        out.append(blocks, at, n); at += n + 4;
    }
    return out;
}

static void open_to_all() {
    Rig r; MemoryHttp h = r.plain("GET", "/v1/hello");
    CHECK(h.code == 200 && h.type == "application/json" && h.answer == "{\"name\":\"octavia-dash\",\"api\":1,\"fw\":\"V13.6\",\"board\":\"ws-s3-lcd-5b\",\"boot\":\"1234ABCD\",\"pairing\":false,\"paired\":true}");
    CHECK(no(r.plain("POST", "/v1/pair", "code=123456"), 403, "closed")); r.access.openPairing(123456, 0);
    CHECK(r.plain("GET", "/v1/hello").answer.find("\"pairing\":true") != std::string::npos);
    CHECK(no(r.plain("POST", "/v1/pair", "code=111111"), 403, "code") && no(r.plain("POST", "/v1/pair"), 403, "code") && no(r.plain("POST", "/v1/pair", "code=1234567890123456789"), 403, "code"));
    CHECK(r.saved.empty()); std::string key; for (int i = 0; i < 32; ++i) key += "c3";
    CHECK(r.plain("POST", "/v1/pair", "code=123456").answer == "{\"key\":\"" + key + "\"}" && r.saved == std::string(32, '\xC3'));
    CHECK(no(r.ask("GET", "/v1/status"), 401, "key")); // the old PC
}
static void closed_list() {
    Rig r; const char *bad[][2] = {{"GET", "/"}, {"GET", ""}, {"GET", "/v1"}, {"GET", "/v1/hello/"}, {"GET", "/v1/hello?x=1"}, {"POST", "/v1/hello"}, {"GET", "/v1/pair"}, {"DELETE", "/v1/logs/LOG/LOG00001.csv"},
        {"PUT", "/v1/logs/LOG/LOG00001.csv"}, {"POST", "/v1/logs/LOG/LOG00001.csv"}, {"POST", "/v1/logs/copied"}, {"POST", "/v1/logs//copied"}, {"GET", "/v1/logs/"}, {"GET", "/v1/logs/LOG/COPIED.TXT"},
        {"GET", "/v1/logs/LOG/../x"}, {"GET", "/v1/logs/LOG%2FLOG00001.csv"}, {"GET", "/v2/status"}, {"HEAD", "/v1/status"}, {"GET", "/v1/can"}, {"POST", "/v1/send"}, {"", ""}};
    for (const auto &b : bad) CHECK(no(r.ask(b[0], b[1]), 404, "unknown"));
    CHECK(no(r.ask("GET", "/v1/logs/LOG/" + std::string(3000, 'a')), 404, "unknown"));
    CHECK(no(r.ask("POST", "/v1/update", std::string(257, 'a')), 400, "request") && no(r.ask("POST", "/v1/update", std::string("version=V1\0;", 12)), 400, "request"));
}
static void signature() {
    Rig r; CHECK(no(r.plain("GET", "/v1/status"), 401, "key"));
    MemoryHttp a("GET", "/v1/status"); r.sign(a, ""); MemoryHttp b = a; r.give(a); r.give(b);
    CHECK(a.code == 200 && b.code == 401 && b.answer == "{\"error\":\"count\",\"last\":1001}"); // heard and sent again
    MemoryHttp c("POST", "/v1/update", "cancel=1"); r.sign(c, "cancel=2"); r.give(c); CHECK(no(c, 401, "key"));
    MemoryHttp d("GET", "/v1/status"); r.sign(d, ""); d.headers["X-Dash-Sign"] += std::string(400, 'a'); r.give(d); CHECK(no(d, 401, "key"));
    CHECK(r.ask("GET", "/v1/status").answer == "{\"fw\":\"V13.6\",\"uptime_s\":100,\"engine\":\"off\",\"rssi\":-55,\"heap_free\":120000,\"heap_min\":0,\"psram_free\":0,\"can\":{\"rx\":0,\"lost\":0,\"errors\":0},"
          "\"card\":{\"state\":\"ready\",\"free_mb\":28000,\"total_mb\":0},\"live\":{\"on\":false,\"allowed\":true,\"dropped\":0},\"clock\":\"net\",\"crash\":false,\"store\":{\"left\":0,\"free\":0,\"erases\":0},\"car\":\"Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual\"}");
}
static void files() {
    Rig r; std::string whole(100000, ' '); for (size_t i = 0; i < whole.size(); ++i) whole[i] = static_cast<char>(i * 2654435761u >> 24);
    r.card.files["/LOG/LOG00001.csv"] = whole; const std::string path = "/v1/logs/LOG/LOG00001.csv"; bool good;
    CHECK(r.ask("GET", "/v1/logs").answer == "{\"files\":[{\"name\":\"LOG/LOG00001.csv\",\"kind\":\"log\",\"bytes\":100000,\"busy\":false,\"copied\":false}]}");
    MemoryHttp h = r.ask("GET", path); CHECK(h.code == 200 && h.type == "application/octet-stream" && file(h.answer, good) == whole && good && r.wakes >= 2);
    CHECK(file(r.ask("GET", path + "?from=4096").answer, good) == whole.substr(4096) && good);
    CHECK(r.ask("GET", path + "?from=100000").answer == std::string(8, '\0')); CHECK(no(r.ask("GET", path + "?from=100001"), 409, "size"));
    for (const char *q : {"?from=", "?from=-1", "?from=1x", "?x=1", "?from=99999999999999999999"}) CHECK(no(r.ask("GET", path + q), 400, "request"));
    CHECK(no(r.ask("GET", "/v1/logs/LOG/LOG00002.csv"), 404, "file"));
    CHECK(no(r.ask("POST", path + "/copied", "bytes=99"), 409, "size") && no(r.ask("POST", path + "/copied"), 400, "request") && r.ask("POST", path + "/copied", "bytes=100000").answer == "{\"ok\":true}");
    CHECK(r.ask("GET", "/v1/logs").answer.find("\"copied\":true") != std::string::npos);
    r.off = false; CHECK(no(r.ask("GET", path), 409, "engine")); CHECK(r.ask("GET", "/v1/logs").code == 200); r.off = true; // the list can be seen on the road
    int polls = 0; r.meanwhile = [&]() { if (++polls == 5) r.off = false; }; h = r.ask("GET", path); CHECK(h.code == 200 && whole.compare(0, file(h.answer, good).size(), file(h.answer, good)) == 0 && !good && h.ends == 1);
    r.off = true; r.meanwhile = nullptr; CHECK(!r.api.filesOn() && file(r.ask("GET", path).answer, good) == whole && good);
    r.card.readError = 50000; h = r.ask("GET", path); CHECK(h.code == 200 && h.answer.substr(h.answer.size() - 4) == "\xFF\xFF\xFF\xFF" && file(h.answer, good).size() == 65536 && !good); r.card.readError = SIZE_MAX;
    r.card.present = false; nowMs += 20000; r.writer.poll(nowMs); CHECK(no(r.ask("GET", path), 503, "card") && no(r.ask("GET", "/v1/logs"), 503, "card"));
    r.card.present = true; nowMs += 40000; r.writer.poll(nowMs); r.writer.poll(nowMs);
    MemoryHttp gone("GET", path); gone.leavesAfter = 20000; r.sign(gone, ""); r.give(gone); CHECK(gone.answer.size() < 60000); CHECK(file(r.ask("GET", path).answer, good) == whole && good); // the PC left
    r.stop = true; CHECK(r.ask("GET", path).code == 503); r.stop = false;
    // A card task that does not move must not hold the request for ever.
    LogWriter stuck; std::vector<char> b(LogReader::MEMORY_BYTES); stuck.reader.begin(b.data()); Api api(r.access, r.update, stuck.reader, r.capture, r, "V13.6");
    MemoryHttp late("GET", path); r.sign(late, ""); const uint32_t t = nowMs; api.run(api.handle(late), late); CHECK(no(late, 503, "card") && nowMs - t < 16000);
    CHECK(!r.card.misuse);
}
static void one_at_a_time() {
    Rig r; r.card.files["/LOG/LOG00001.csv"] = "12345"; MemoryHttp a("GET", "/v1/logs"), b("GET", "/v1/logs/LOG/LOG00001.csv"), c("GET", "/v1/live"), d("GET", "/v1/live"); bool good;
    r.sign(a, ""); r.sign(b, ""); r.sign(c, ""); r.sign(d, ""); const ApiJob first = r.api.handle(a); CHECK(first == ApiJob::List && r.api.handle(b) == ApiJob::None && no(b, 503, "taken"));
    const ApiJob live = r.api.handle(c); CHECK(live == ApiJob::Live && r.api.handle(d) == ApiJob::None && no(d, 503, "taken")); r.api.drop(live, c); CHECK(no(c, 503, "taken") && !r.api.liveOn());
    r.api.run(first, a); CHECK(a.code == 200); CHECK(file(r.ask("GET", "/v1/logs/LOG/LOG00001.csv").answer, good) == "12345" && good);
}
static void live() {
    Rig r; int turn = 0;
    r.meanwhile = [&]() { // what the rest of the board does
        if (++turn == 1) { CHECK(r.capture.liveOn()); r.capture.marker("INFO,fmt=1"); }
        const uint8_t d[2] = {static_cast<uint8_t>(turn), 7}; for (int i = 0; i < 30; ++i) r.capture.received(0x7E8, false, false, d, 2);
        if (turn == 10) r.allowed = false;
    };
    const uint8_t old[1] = {1}; r.capture.received(1, false, false, old, 1);
    MemoryHttp h = r.ask("GET", "/v1/live"); std::string usb; char line[CAPTURE_LINE_SIZE]; while (const size_t n = r.capture.usb().peek(line)) { usb.append(line, n); r.capture.usb().pop(); }
    usb.erase(0, usb.find('\n') + 1); // the frame from before
    CHECK(h.code == 200 && h.ends == 1 && usb.compare(0, h.answer.size(), h.answer) == 0 && h.answer.find(",INFO,") != std::string::npos && h.answer.size() > 7000 && h.answer.back() == '\n');
    CHECK(!r.capture.liveOn() && !r.api.liveOn() && r.capture.counters.liveDropped == 0); CHECK(no(r.ask("GET", "/v1/live"), 409, "off"));
    r.allowed = true; turn = 0; MemoryHttp gone("GET", "/v1/live"); gone.leavesAfter = 300; r.meanwhile = [&]() { if (++turn < 100) r.capture.marker("INFO,fmt=1"); else r.stop = true; }; r.sign(gone, ""); r.give(gone);
    CHECK(turn < 100 && !r.capture.liveOn()); // the PC left, so the board stops too
    // Few large packets: each one takes time from the screen. At 60 frames a second, at most 5 a second.
    r.stop = false; const uint32_t from = nowMs; uint32_t sent = 0; r.meanwhile = [&]() {
        if (sent == 0) r.capture.marker("INFO,fmt=1");
        for (; sent < (nowMs - from) * 60 / 1000; ++sent) r.capture.received(0x7E8, false, false, old, 1);
        if (nowMs - from >= 10000) r.stop = true; };
    h = r.ask("GET", "/v1/live"); CHECK(h.writes <= 50 && h.writes >= 20 && std::count(h.answer.begin(), h.answer.end(), '\n') > 580);
}
static void updates() {
    Rig r; const std::string p = std::string(9000, 'x') + "OCTAVIA3-DASH;board=ws-s3-lcd-5b;version=V13.7;" + std::string(9000, 'y'); uint8_t o[32]; char sum[SHA256_TEXT];
    { Sha256 s; s.update(p.data(), p.size()); s.finish(o); hexText(o, 32, sum); } const std::string body = "version=V13.7;board=ws-s3-lcd-5b;bytes=" + std::to_string(p.size()) + ";sha256=" + sum;
    CHECK(r.ask("GET", "/v1/update").answer == "{\"state\":\"none\",\"version\":\"\",\"bytes\":0,\"received\":0}");
    const auto put = [&](const std::string &data) { MemoryHttp h("PUT", "/v1/update", data); r.sign(h, p); r.give(h); return h; };
    CHECK(no(put(p), 409, "confirm")); CHECK(r.ask("POST", "/v1/update", body).answer.find("\"state\":\"offered\",\"version\":\"V13.7\"") != std::string::npos); CHECK(no(put(p), 409, "confirm"));
    CHECK(r.ask("POST", "/v1/update", "cancel=1").answer.find("\"none\"") != std::string::npos);
    r.off = false; CHECK(no(r.ask("POST", "/v1/update", body), 409, "engine")); r.off = true; r.ask("POST", "/v1/update", body); r.update.answer(true, nowMs);
    { MemoryHttp h("PUT", "/v1/update", p); r.sign(h, "something else"); r.give(h); CHECK(no(h, 401, "key") && h.at == 0 && r.memory.data.empty()); } // refused before anything is read
    CHECK(no(put(p.substr(0, p.size() - 1) + "z"), 409, "damaged") && !r.memory.starts && r.restarts == 0); CHECK(r.ask("GET", "/v1/update").answer.find("failed") != std::string::npos);
    r.ask("POST", "/v1/update", body); r.update.answer(true, nowMs); CHECK(put(p).answer == "{\"ok\":true}" && r.memory.starts && r.memory.data == p && r.restarts == 1 && !r.api.filesOn());
    for (const char *bad : {"", "version=V13.7", "version=V13.7;board=ws-s3-lcd-5b;bytes=x;sha256=1", "version=V1;board=ws-s3-lcd-5b;bytes=1;sha256=1"}) CHECK(no(r.ask("POST", "/v1/update", bad), 400, "request"));
    CHECK(no(r.ask("POST", "/v1/update", "version=V13.7;board=ws-s3-lcd-5b;bytes=99999999999;sha256=" + std::string(sum)), 413, "large"));
    CHECK(no(r.ask("POST", "/v1/update", "version=V13.7;board=other;bytes=5;sha256=" + std::string(sum)), 409, "board"));
}
int main() {
    open_to_all(); closed_list(); signature(); files(); one_at_a_time(); live(); updates();
    printf("api: %d checks, %d failures\n", checks, failures); return failures != 0;
}
