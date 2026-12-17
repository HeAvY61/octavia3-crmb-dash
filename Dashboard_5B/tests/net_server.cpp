// The real answers of the board (src/net/api.cpp, with the real card task and the real capture)
// on a socket of the PC, 127.0.0.1. pc_app/tests/test_board_firmware.py talks to it with the
// application itself, so a difference between the two programs is seen without a board.
// g++ -std=c++17 -Wall -Wextra -O1 tests/net_server.cpp src/net/api.cpp src/net/access.cpp src/net/firmware_update.cpp src/net/sha256.cpp src/log_format.cpp src/obd_extra.cpp src/can_capture.cpp src/screen_shot.cpp -lws2_32 -o net_server
// Not compiled by Arduino. Commands on the standard input, one on a line; "ok" after each.
#include <winsock2.h>
#undef ERROR
#include "../src/sd_logger.cpp"
#include "../src/net/api.h"
#include "../src/usb_files.h"
#include <chrono>
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include "fakes/fake_card.h"

static uint32_t nowMs() { return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }
static int64_t nowUs() { return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Memory final : FirmwareSlot {
    std::vector<char> data; std::atomic<bool> starts{false};
    uint32_t room() override { return 0x300000; }
    char *hold(uint32_t bytes) override { data.assign(bytes, 0); return data.data(); }
    bool install(uint32_t) override { return starts = true; }
    void letGo() override {}
};

struct World final : ApiBoard {
    FakeCard card; LogWriter writer; Access access; FirmwareUpdate update; Memory memory; CanCapture capture; std::mutex cardLock;
    std::vector<char> rows = std::vector<char>(16384), events = std::vector<char>(16384), blocks = std::vector<char>(LogReader::MEMORY_BYTES), text = std::vector<char>(4096);
    std::vector<CopiedList::Entry> copied = std::vector<CopiedList::Entry>(CopiedList::ENTRIES);
    std::vector<CaptureCell> usb = std::vector<CaptureCell>(1024), sd = std::vector<CaptureCell>(1024), net = std::vector<CaptureCell>(CAPTURE_LIVE_CELLS);
    char version[20] = "V13.6"; Api api{access, update, writer.reader, capture, *this, version};
    UsbFiles usbFiles;
    std::atomic<bool> off{true}, allowed{true}, can{false}, restarting{false}; uint32_t boot = 0x1234ABCD; uint8_t key[SHA256_BYTES]; bool hasKey = false;
    void start() { access.begin(boot, hasKey ? key : nullptr); }
    World() {
        start(); update.begin(memory, version, false); writer.begin(card, rows.data(), events.data(), 16384); writer.setReader(blocks.data(), copied.data());
        capture.begin(usb.data(), sd.data(), 1024, text.data(), 4096, nowUs); capture.beginLive(net.data(), CAPTURE_LIVE_CELLS); 
    }
    void status(BoardStatus &s) override { s.uptimeS = nowMs() / 1000; s.engineOff = off; s.rssi = -55; s.heapFree = 120000; s.heapMin = 90000; s.card = "ready"; s.cardFreeMb = 28000; s.cardTotalMb = 30000; s.clock = "net"; }
    bool engineOff() override { return off; }
    uint32_t now() override { return nowMs(); }
    void sleep(uint32_t ms) override { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
    void random(uint8_t *out, size_t size) override { for (size_t i = 0; i < size; ++i) out[i] = static_cast<uint8_t>(rand()); }
    void saveKey(const uint8_t (&k)[SHA256_BYTES]) override { memcpy(key, k, sizeof(key)); hasKey = true; }
    void wakeCard() override {}
    void restart() override { restarting = true; }
    bool stopping() override { return false; }
    bool liveAllowed() override { return allowed; }
    void cardTask() { for (;; sleep(1)) { std::lock_guard<std::mutex> g(cardLock); writer.poll(nowMs()); } }
    void canTask() {
        for (uint32_t i = 0;; ++i, sleep(10)) {
            if (!can) continue;
            if (i % 100 == 0) { capture.marker("INFO,fmt=1;fw=%s;boot=%08lX;mode=NORMAL;rtc=2026-12-16T10:20:30;rtc_ok=1", version, static_cast<unsigned long>(boot)); capture.stat(); }
            const uint8_t ask[8] = {3, 0x22, 0xF4, 0x0C, 0x55, 0x55, 0x55, 0x55}, got[8] = {5, 0x62, 0xF4, 0x0C, 0x0C, static_cast<uint8_t>(i), 0x55, 0x55};
            capture.sent(0x7E0, false, ask, 8); capture.received(0x7E8, false, false, got, 8);
        }
    }
};
static World world;

// As the server of ESP-IDF: at most 512 bytes for the address and 1024 for the headers, then its
// own answers, which are not JSON; chunks; the connection ends with the answer.
class Connection final : public HttpExchange {
public:
    explicit Connection(SOCKET s) : s_(s) {}
    ~Connection() { shutdown(s_, SD_SEND); char rest[512]; while (recv(s_, rest, sizeof(rest), 0) > 0) {} closesocket(s_); }
    bool readHead() {
        std::string head; char c;
        while (head.size() < 8192 && head.find("\r\n\r\n") == std::string::npos) { if (recv(s_, &c, 1, 0) != 1) return false; head += c; }
        std::istringstream lines(head); std::string protocol, line; lines >> method_ >> target_ >> protocol; std::getline(lines, line);
        if (target_.size() > 512) return own("414 URI Too Long");
        if (head.size() > 1024 + target_.size()) return own("431 Request Header Fields Too Large");
        while (std::getline(lines, line) && line.size() > 1) { const size_t at = line.find(": "); if (at != std::string::npos) headers_.push_back({line.substr(0, at), line.substr(at + 2, line.size() - at - 3)}); }
        char size[16] = ""; if (header("Content-Length", size, sizeof(size))) left_ = total_ = static_cast<uint32_t>(strtoul(size, nullptr, 10));
        return true;
    }
    const char *method() override { return method_.c_str(); }
    const char *target() override { return target_.c_str(); }
    bool header(const char *name, char *out, size_t size) override {
        for (const auto &h : headers_) if (_stricmp(h.first.c_str(), name) == 0 && h.second.size() < size) { strcpy(out, h.second.c_str()); return true; }
        return false;
    }
    uint32_t bodySize() override { return total_; }
    int read(char *out, size_t size) override { const int got = recv(s_, out, static_cast<int>(size < left_ ? size : left_), 0); if (got > 0) left_ -= static_cast<uint32_t>(got); return got; }
    bool begin(int code, const char *type) override { return raw("HTTP/1.1 " + std::to_string(code) + " X\r\nContent-Type: " + type + "\r\nTransfer-Encoding: chunked\r\n\r\n"); }
    bool write(const void *data, size_t size) override { char n[16]; snprintf(n, sizeof(n), "%x\r\n", static_cast<unsigned>(size)); return raw(n) && raw(std::string(static_cast<const char *>(data), size)) && raw("\r\n"); }
    void end() override { raw("0\r\n\r\n"); }
private:
    bool own(const char *what) { raw(std::string("HTTP/1.1 ") + what + "\r\nContent-Type: text/html\r\nContent-Length: 4\r\n\r\nno!\n"); return false; }
    bool raw(const std::string &data) { for (size_t at = 0; at < data.size();) { const int n = send(s_, data.data() + at, static_cast<int>(data.size() - at), 0); if (n < 1) return false; at += static_cast<size_t>(n); } return true; }
    SOCKET s_; std::string method_, target_; std::vector<std::pair<std::string, std::string>> headers_; uint32_t left_ = 0, total_ = 0;
};

// V13.7: the USB cable, as a socket: the same two writers and the same turns as usbTask() of src/can_capture.cpp.
struct Cable final : CapturePort {
    SOCKET s = INVALID_SOCKET; bool plugged = true;
    bool connected() override { return plugged; }
    size_t room() override { fd_set w; FD_ZERO(&w); FD_SET(s, &w); timeval none{0, 0}; return select(0, nullptr, &w, nullptr, &none) == 1 ? 4096 : 0; }
    size_t write(const char *data, size_t size) override {
        for (size_t at = 0; at < size;) { const int n = send(s, data + at, static_cast<int>(size - at), 0); if (n < 1) { plugged = false; break; } at += static_cast<size_t>(n); }
        return size;
    }
};
static uint16_t listenHere(SOCKET &s) {
    s = socket(AF_INET, SOCK_STREAM, 0); sockaddr_in address{}; address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_LOOPBACK); int size = sizeof(address);
    if (bind(s, reinterpret_cast<sockaddr *>(&address), size) != 0 || listen(s, 8) != 0) return 0;
    getsockname(s, reinterpret_cast<sockaddr *>(&address), &size); return ntohs(address.sin_port);
}
static void usbTask(SOCKET listener) {
    static UsbWriter writer;
    for (;;) {
        Cable port; port.s = accept(listener, nullptr, nullptr); if (port.s == INVALID_SOCKET) continue;
        while (port.plugged) {
            fd_set r; FD_ZERO(&r); FD_SET(port.s, &r); timeval none{0, 0}; char text[64];
            if (select(0, &r, nullptr, nullptr, &none) == 1) { const int n = recv(port.s, text, sizeof(text), 0); if (n < 1) break; for (int i = 0; i < n; ++i) world.usbFiles.feed(text[i], nowMs()); }
            bool wrote = writer.poll(world.capture, port, nowMs()); wrote = world.usbFiles.poll(port, nowMs()) || wrote;
            world.sleep(wrote ? 1 : 4);
        }
        closesocket(port.s);
    }
}

static bool command(const std::string &line) {
    std::istringstream in(line); std::string what, a; uint32_t n = 0; in >> what >> a >> n;
    if (what == "engine") world.off = a == "off";
    else if (what == "live") world.allowed = a == "on";
    else if (what == "can") world.can = a == "on";
    else if (what == "code") world.access.openPairing(static_cast<uint32_t>(std::stoul(a)), nowMs());
    else if (what == "forget") world.access.forget();
    else if (what == "answer") world.update.answer(a == "yes", nowMs());
    else if (what == "restart") { // a = the version that runs now
        snprintf(world.version, sizeof(world.version), "%s", a.c_str()); ++world.boot; world.start(); world.restarting = false; world.update.begin(world.memory, world.version, n != 0);
    }
    else if (what == "kept") world.update.kept();
    else if (what == "file") { // name, size; byte i = i * 2654435761 >> 24
        std::string data(n, ' '); for (uint32_t i = 0; i < n; ++i) data[i] = static_cast<char>(i * 2654435761u >> 24);
        std::lock_guard<std::mutex> g(world.cardLock); world.card.files["/" + a] = data;
    }
    else if (what == "card") { std::lock_guard<std::mutex> g(world.cardLock); world.card.readError = a == "bad" ? n : SIZE_MAX; }
    else if (what == "ask") { if (a == "restarting") return world.restarting; if (a == "misuse") return !world.card.misuse; return false; }
    else return false;
    return true;
}

int main() {
    WSADATA data; WSAStartup(MAKEWORD(2, 2), &data); SOCKET s, cable; const unsigned network = listenHere(s), usb = listenHere(cable);
    if (network == 0 || usb == 0) return 1;
    printf("%u %u\n", network, usb); fflush(stdout); std::thread(usbTask, cable).detach();
    world.usbFiles.begin(world.writer.reader, []() -> bool { return world.off; }, [] {});
    std::thread([]() { world.cardTask(); }).detach(); std::thread([]() { world.canTask(); }).detach();
    std::thread([s]() {
        for (;;) { const SOCKET one = accept(s, nullptr, nullptr); if (one == INVALID_SOCKET) continue; std::thread([one]() { Connection c(one); if (c.readHead()) world.api.run(world.api.handle(c), c); }).detach(); }
    }).detach();
    for (std::string line; std::getline(std::cin, line);) { printf("%s\n", command(line) ? "ok" : "no"); fflush(stdout); }
    _exit(0);
}
