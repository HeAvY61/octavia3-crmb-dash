#pragma once

#include <atomic>
#include <stddef.h>
#include <stdint.h>

#include "../can_capture.h"
#include "../sd/log_reader.h"
#include "access.h"
#include "firmware_update.h"
#include "http_exchange.h"

/*
 * The answers of the board to the PC: pc_app/docs/NETWORK_EN.md. The list of requests is closed
 * and nothing in it can send something on the CAN bus.
 *
 * handle() answers the short requests. For the long ones (files, live, a new version) it returns
 * a job, which another task runs with run(), so that the server can go on. At most one job with
 * files and one live at a time.
 *
 * The server of ESP-IDF is in src/net/server.cpp; here there is no Arduino dependency:
 * tests/test_api.cpp, and tests/net_server.cpp for the PC application itself.
 */
struct BoardStatus {
    uint32_t uptimeS = 0;
    bool engineOff = false;
    int rssi = 0;
    uint32_t heapFree = 0, heapMin = 0, psramFree = 0;
    uint32_t canReceived = 0, canLost = 0, canErrors = 0;
    const char *card = "none";
    uint32_t cardFreeMb = 0, cardTotalMb = 0;
    const char *clock = "none"; // net, set, none
    bool crash = false;         // a report of a crash waits in the flash
    uint8_t storeLeft = 0, storeFree = 0; // the memory of the networks: src/net/net_memory.h
    uint16_t storeErases = 0;
    char car[80] = "";          // V13.9: make, model, year, engine, gearbox; never the VIN
};

// The rest of the board.
class ApiBoard {
public:
    virtual void status(BoardStatus &status) = 0;
    virtual bool engineOff() = 0;
    virtual uint32_t now() = 0;
    virtual void sleep(uint32_t ms) = 0;
    virtual void random(uint8_t *out, size_t size) = 0;
    virtual void saveKey(const uint8_t (&key)[SHA256_BYTES]) = 0;
    virtual void wakeCard() = 0;  // there is a request in the LogReader
    virtual void restart() = 0;   // soon: the answer still has to leave
    virtual bool stopping() = 0;  // the network is being closed
    virtual bool liveAllowed() = 0;

protected:
    ~ApiBoard() = default;
};

enum class ApiJob : uint8_t { None, List, File, Copied, Program, Live };

class Api {
public:
    static constexpr size_t BODY_MAX = 256;
    static constexpr uint32_t CARD_WAIT_MS = 15000;

    Api(Access &access, FirmwareUpdate &update, sdlog::LogReader &reader, CanCapture &capture, ApiBoard &board, const char *version)
        : access_(access), update_(update), reader_(reader), capture_(capture), board_(board), version_(version) {}

    ApiJob handle(HttpExchange &http); // None: answered
    void run(ApiJob job, HttpExchange &http);
    void drop(ApiJob job, HttpExchange &http); // nobody can run it now
    bool liveOn() const { return liveTaken_; }
    bool filesOn() const { return reader_.claimed(); }

private:
    void refuse(HttpExchange &http, const char *word);
    void say(HttpExchange &http, const char *json);
    bool readBody(HttpExchange &http, char (&body)[BODY_MAX + 1]);
    ApiJob claim(ApiJob job, HttpExchange &http);
    void hello(HttpExchange &http);
    void pair(HttpExchange &http, const char *body);
    void status(HttpExchange &http);
    void updateState(HttpExchange &http);
    void offer(HttpExchange &http, const char *body);
    void fromCard(ApiJob job, HttpExchange &http);
    void program(HttpExchange &http);
    void live(HttpExchange &http);

    Access &access_;
    FirmwareUpdate &update_;
    sdlog::LogReader &reader_;
    CanCapture &capture_;
    ApiBoard &board_;
    const char *version_;
    std::atomic<bool> liveTaken_{false};
    // The job with files.
    char name_[SHOT_NAME_SIZE] = "";
    uint64_t number_ = 0;
};
