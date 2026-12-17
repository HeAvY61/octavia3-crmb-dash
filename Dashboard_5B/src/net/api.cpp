#include "api.h"

#include <stdio.h>
#include <string.h>

using namespace sdlog;

namespace {

constexpr char JSON[] = "application/json", BYTES[] = "application/octet-stream";
constexpr size_t TARGET_MAX = 512;
constexpr uint32_t LIVE_PAUSE_MS = 250; // the records of this time leave together; at 50 ms the busy screen lost 1.6 pictures a second
constexpr uint32_t CARD_ERROR = 0xFFFFFFFF;

struct Crc32 { // the one from zip
    uint32_t value[256];
    constexpr Crc32() : value() {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t crc = i;
            for (int bit = 0; bit < 8; ++bit) crc = crc & 1 ? crc >> 1 ^ 0xEDB88320u : crc >> 1;
            value[i] = crc;
        }
    }
    uint32_t of(const char *data, size_t size) const {
        uint32_t crc = 0xFFFFFFFF;
        while (size-- > 0) crc = crc >> 8 ^ value[(crc ^ static_cast<uint8_t>(*data++)) & 255];
        return ~crc;
    }
};
constexpr Crc32 CRC32;

bool writeNumber(HttpExchange &http, uint32_t value) {
    const uint8_t bytes[4] = {static_cast<uint8_t>(value), static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value >> 16),
                              static_cast<uint8_t>(value >> 24)};
    return http.write(bytes, sizeof(bytes));
}

bool readNumber(const char *text, uint64_t &value) {
    value = 0;
    size_t digits = 0;
    for (; *text >= '0' && *text <= '9' && digits < 18; ++text, ++digits) value = value * 10 + static_cast<uint64_t>(*text - '0');
    return digits > 0 && *text == '\0';
}

// The body of a request: name=value;name=value. false: missing, or it does not fit.
bool field(const char *body, const char *name, char *out, size_t size) {
    const size_t length = strlen(name);
    for (const char *at = body; at != nullptr && *at != '\0'; at = strchr(at, ';'), at = at != nullptr ? at + 1 : nullptr) {
        if (strncmp(at, name, length) != 0 || at[length] != '=') continue;
        at += length + 1;
        const size_t value = strcspn(at, ";");
        if (value >= size) return false;
        memcpy(out, at, value);
        out[value] = '\0';
        return true;
    }
    return false;
}
bool field(const char *body, const char *name, uint64_t &value) {
    char text[20];
    return field(body, name, text, sizeof(text)) && readNumber(text, value);
}

int codeOf(const char *word) {
    struct Code { const char *word; int code; };
    constexpr Code CODES[] = {{"key", 401}, {"count", 401}, {"closed", 403}, {"code", 403}, {"unknown", 404}, {"file", 404},
                              {"request", 400}, {"large", 413}, {"card", 503}, {"taken", 503}};
    for (const Code &x : CODES)
        if (strcmp(word, x.word) == 0) return x.code;
    return 409;
}

// ---- The closed list of requests.
enum class Route : uint8_t { Unknown, Hello, Pair, Status, List, Live, UpdateState, Offer, Program, File, Copied };
struct Known {
    const char *method, *path;
    Route route;
};
constexpr Known ROUTES[] = {
    {"GET", "/v1/hello", Route::Hello},   {"POST", "/v1/pair", Route::Pair},         {"GET", "/v1/status", Route::Status},
    {"GET", "/v1/logs", Route::List},     {"GET", "/v1/live", Route::Live},          {"GET", "/v1/update", Route::UpdateState},
    {"POST", "/v1/update", Route::Offer}, {"PUT", "/v1/update", Route::Program},
};
constexpr char LOGS[] = "/v1/logs/", COPIED[] = "/copied";

// name: for a file, LOG/... or SHOT/...; query: what follows "?", or "".
Route findRoute(const char *method, const char *target, char (&name)[SHOT_NAME_SIZE], const char *&query) {
    const size_t length = strcspn(target, "?");
    query = target[length] == '?' ? target + length + 1 : "";
    for (const Known &x : ROUTES)
        if (strcmp(method, x.method) == 0 && strlen(x.path) == length && strncmp(target, x.path, length) == 0) return *query == '\0' ? x.route : Route::Unknown;
    constexpr size_t START = sizeof(LOGS) - 1, END = sizeof(COPIED) - 1;
    if (length <= START || strncmp(target, LOGS, START) != 0) return Route::Unknown;
    Route route = Route::File;
    size_t size = length - START;
    if (strcmp(method, "POST") == 0) {
        if (size <= END || strncmp(target + length - END, COPIED, END) != 0) return Route::Unknown;
        size -= END;
        route = Route::Copied;
    } else if (strcmp(method, "GET") != 0) {
        return Route::Unknown;
    }
    if (size >= sizeof(name)) return Route::Unknown;
    memcpy(name, target + START, size);
    name[size] = '\0';
    KnownFile file;
    return knownFile(name, file) ? route : Route::Unknown;
}

} // namespace

// ---- Short answers -----------------------------------------------------------

void Api::say(HttpExchange &http, const char *json) {
    if (http.begin(200, JSON)) http.write(json, strlen(json));
    http.end();
}

void Api::refuse(HttpExchange &http, const char *word) {
    char text[80];
    if (strcmp(word, "count") == 0)
        snprintf(text, sizeof(text), "{\"error\":\"count\",\"last\":%llu}", static_cast<unsigned long long>(access_.lastCount()));
    else
        snprintf(text, sizeof(text), "{\"error\":\"%s\"}", word);
    if (http.begin(codeOf(word), JSON)) http.write(text, strlen(text));
    http.end();
}

bool Api::readBody(HttpExchange &http, char (&body)[BODY_MAX + 1]) {
    const size_t size = http.bodySize();
    if (size > BODY_MAX) return false;
    for (size_t at = 0; at < size;) {
        const int got = http.read(body + at, size - at);
        if (got < 1) return false;
        at += static_cast<size_t>(got);
    }
    body[size] = '\0';
    return strlen(body) == size;
}

void Api::hello(HttpExchange &http) {
    char text[200];
    snprintf(text, sizeof(text), "{\"name\":\"octavia-dash\",\"api\":1,\"fw\":\"%s\",\"board\":\"%s\",\"boot\":\"%s\",\"pairing\":%s,\"paired\":%s}",
             version_, FIRMWARE_BOARD, access_.boot(), access_.pairingOpen(board_.now()) ? "true" : "false", access_.paired() ? "true" : "false");
    say(http, text);
}

void Api::pair(HttpExchange &http, const char *body) {
    char code[16] = "";
    uint8_t key[SHA256_BYTES];
    field(body, "code", code, sizeof(code));
    board_.random(key, sizeof(key));
    const char *word = access_.pair(code, key, board_.now());
    if (word != nullptr) return refuse(http, word);
    board_.saveKey(key);
    char text[SHA256_TEXT + 16], hex[SHA256_TEXT];
    hexText(key, sizeof(key), hex);
    snprintf(text, sizeof(text), "{\"key\":\"%s\"}", hex);
    say(http, text);
}

void Api::status(HttpExchange &http) {
    BoardStatus s;
    board_.status(s);
    const auto n = [](uint32_t value) { return static_cast<unsigned long>(value); };
    char text[768];
    snprintf(text, sizeof(text),
             "{\"fw\":\"%s\",\"uptime_s\":%lu,\"engine\":\"%s\",\"rssi\":%d,\"heap_free\":%lu,\"heap_min\":%lu,\"psram_free\":%lu,"
             "\"can\":{\"rx\":%lu,\"lost\":%lu,\"errors\":%lu},\"card\":{\"state\":\"%s\",\"free_mb\":%lu,\"total_mb\":%lu},"
             "\"live\":{\"on\":%s,\"allowed\":%s,\"dropped\":%lu},\"clock\":\"%s\",\"crash\":%s,"
             "\"store\":{\"left\":%u,\"free\":%u,\"erases\":%u},\"car\":\"%s\"}",
             version_, n(s.uptimeS), s.engineOff ? "off" : "running", s.rssi, n(s.heapFree), n(s.heapMin), n(s.psramFree), n(s.canReceived),
             n(s.canLost), n(s.canErrors), s.card, n(s.cardFreeMb), n(s.cardTotalMb), liveTaken_ ? "true" : "false",
             board_.liveAllowed() ? "true" : "false", n(capture_.counters.liveDropped), s.clock, s.crash ? "true" : "false",
             s.storeLeft, s.storeFree, s.storeErases, s.car);
    say(http, text);
}

void Api::updateState(HttpExchange &http) {
    const UpdateView view = update_.view(board_.now());
    char text[160];
    snprintf(text, sizeof(text), "{\"state\":\"%s\",\"version\":\"%s\",\"bytes\":%lu,\"received\":%lu}", updateStateName(view.state), view.version,
             static_cast<unsigned long>(view.bytes), static_cast<unsigned long>(view.received));
    say(http, text);
}

void Api::offer(HttpExchange &http, const char *body) {
    char version[32] = "", board[40] = "", sha256[SHA256_TEXT] = "", cancel[2] = "";
    uint64_t bytes = 0;
    if (field(body, "cancel", cancel, sizeof(cancel))) {
        update_.cancel();
        return updateState(http);
    }
    if (!field(body, "version", version, sizeof(version)) || !field(body, "board", board, sizeof(board)) ||
        !field(body, "sha256", sha256, sizeof(sha256)) || !field(body, "bytes", bytes))
        return refuse(http, "request");
    const uint32_t size = bytes > 0xFFFFFFFF ? 0xFFFFFFFF : static_cast<uint32_t>(bytes);
    const char *word = update_.offer(version, board, size, sha256, board_.engineOff(), board_.now());
    if (word != nullptr) return refuse(http, word);
    updateState(http);
}

// ---- Which request it is -----------------------------------------------------

ApiJob Api::claim(ApiJob job, HttpExchange &http) {
    if (job == ApiJob::Live ? !liveTaken_.exchange(true) : reader_.claim()) return job; // the cable may be reading files
    refuse(http, "taken");
    return ApiJob::None;
}

ApiJob Api::handle(HttpExchange &http) {
    const char *method = http.method(), *target = http.target(), *query = "";
    char name[SHOT_NAME_SIZE] = "", body[BODY_MAX + 1] = "", digest[SHA256_TEXT] = "", count[24] = "", sign[SHA256_TEXT] = "";
    const Route route = strlen(target) < TARGET_MAX ? findRoute(method, target, name, query) : Route::Unknown;
    if (route == Route::Unknown) return refuse(http, "unknown"), ApiJob::None;
    if (route == Route::Program) {
        // Signed with the SHA-256 announced before: the body is not read yet.
        if (!update_.expected(digest, board_.now())) return refuse(http, "confirm"), ApiJob::None;
    } else {
        if (!readBody(http, body)) return refuse(http, "request"), ApiJob::None;
        uint8_t sum[SHA256_BYTES];
        Sha256 hash;
        hash.update(body, strlen(body));
        hash.finish(sum);
        hexText(sum, sizeof(sum), digest);
    }
    if (route == Route::Hello) return hello(http), ApiJob::None;
    if (route == Route::Pair) return pair(http, body), ApiJob::None;

    http.header("X-Dash-Count", count, sizeof(count));
    http.header("X-Dash-Sign", sign, sizeof(sign));
    const char *word = access_.check(method, target, count, sign, digest);
    if (word != nullptr) return refuse(http, word), ApiJob::None;

    uint64_t number = 0;
    switch (route) {
        case Route::Status: return status(http), ApiJob::None;
        case Route::UpdateState: return updateState(http), ApiJob::None;
        case Route::Offer: return offer(http, body), ApiJob::None;
        case Route::Program: return claim(ApiJob::Program, http);
        case Route::List: return claim(ApiJob::List, http);
        case Route::Live:
            if (!board_.liveAllowed()) return refuse(http, "off"), ApiJob::None;
            return claim(ApiJob::Live, http);
        default: break;
    }
    const bool file = route == Route::File;
    if (!(file ? *query == '\0' || field(query, "from", number) : field(body, "bytes", number))) return refuse(http, "request"), ApiJob::None;
    if (file && !board_.engineOff()) return refuse(http, "engine"), ApiJob::None;
    const ApiJob job = claim(file ? ApiJob::File : ApiJob::Copied, http);
    if (job == ApiJob::None) return job;
    memcpy(name_, name, sizeof(name_)); // only the one who has claimed the files writes these
    number_ = number;
    return job;
}

// ---- Long answers ------------------------------------------------------------

void Api::run(ApiJob job, HttpExchange &http) {
    if (job == ApiJob::None) return;
    if (job == ApiJob::Live) {
        live(http);
        liveTaken_ = false;
        return;
    }
    if (job == ApiJob::Program) program(http);
    else fromCard(job, http);
    reader_.leave();
}

void Api::drop(ApiJob job, HttpExchange &http) {
    if (job == ApiJob::None) return;
    refuse(http, "taken");
    if (job == ApiJob::Live) liveTaken_ = false;
    else reader_.leave();
}

void Api::fromCard(ApiJob job, HttpExchange &http) {
    const uint32_t asked = board_.now();
    const ReadWant want = job == ApiJob::List ? ReadWant::List : job == ApiJob::File ? ReadWant::File : ReadWant::Copied;
    while (!reader_.ask(want, name_, number_)) { // the card task is still ending the one before
        if (board_.now() - asked >= CARD_WAIT_MS) return refuse(http, "card");
        board_.sleep(5);
    }
    board_.wakeCard();
    uint32_t waiting = board_.now(), total = 0;
    bool begun = false;
    for (;;) {
        const char *data = nullptr;
        size_t size = 0;
        const ReadNext next = reader_.next(data, size);
        // The engine has started, or the network closes: the PC sees an answer without its end.
        const bool given_up = board_.stopping() || (job == ApiJob::File && !board_.engineOff());
        const bool late = next == ReadNext::Wait && board_.now() - waiting >= CARD_WAIT_MS;
        if (next == ReadNext::Wait && !given_up && !late) {
            board_.sleep(2);
            continue;
        }
        const ReadEnd why = next == ReadNext::End ? reader_.ended() : ReadEnd::Card;
        const bool good = next == ReadNext::Block || why == ReadEnd::Done;
        if (!begun) {
            if (given_up || !good) {
                refuse(http, board_.stopping() ? "taken" : given_up ? "engine" : why == ReadEnd::NotFound ? "file" : why == ReadEnd::Busy ? "busy" : why == ReadEnd::Size ? "size" : "card");
                break;
            }
            if (job == ApiJob::Copied) {
                say(http, "{\"ok\":true}");
                break;
            }
            if (!http.begin(200, job == ApiJob::List ? JSON : BYTES)) break;
            begun = true;
        }
        if (next == ReadNext::Block && !given_up) {
            const bool sent = job == ApiJob::List ? http.write(data, size)
                                                  : writeNumber(http, static_cast<uint32_t>(size)) && http.write(data, size) &&
                                                        writeNumber(http, CRC32.of(data, size));
            reader_.release();
            total += static_cast<uint32_t>(size);
            waiting = board_.now();
            if (sent) continue;
        } else if (!given_up && job == ApiJob::File) {
            if (good) writeNumber(http, 0) && writeNumber(http, total);
            else writeNumber(http, CARD_ERROR);
        }
        http.end();
        break;
    }
    reader_.close();
    board_.wakeCard(); // to close its file
}

void Api::program(HttpExchange &http) {
    const char *word = update_.receive(http, [](void *board) { return static_cast<ApiBoard *>(board)->engineOff(); }, &board_, board_.now());
    if (word != nullptr) return refuse(http, word);
    say(http, "{\"ok\":true}");
    board_.restart();
}

// The same lines as on USB, without the texts of the board.
void Api::live(HttpExchange &http) {
    char batch[2048];
    if (!http.begin(200, BYTES)) return;
    capture_.startLive();
    for (bool here = true; here && board_.liveAllowed() && !board_.stopping();) {
        size_t size = 0;
        while (size + CAPTURE_LINE_SIZE <= sizeof(batch)) {
            const size_t length = capture_.live().peek(batch + size);
            if (length == 0) break;
            capture_.live().pop();
            size += length;
        }
        if (size > 0) here = http.write(batch, size);
        if (size + CAPTURE_LINE_SIZE <= sizeof(batch)) board_.sleep(LIVE_PAUSE_MS);
    }
    capture_.stopLive();
    http.end();
}
