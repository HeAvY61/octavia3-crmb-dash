#include "firmware_update.h"

#include <stdio.h>
#include <string.h>

namespace {

// V13.7, V13.6-t2
bool goodVersion(const char *text) {
    if (text[0] != 'V' || text[1] < '0' || text[1] > '9' || strlen(text) >= FIRMWARE_VERSION_SIZE) return false;
    for (; *text != '\0'; ++text) {
        const char c = *text;
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '.' || c == '_' || c == '-')) return false;
    }
    return true;
}

} // namespace

const char *updateStateName(UpdateState state) {
    switch (state) {
        case UpdateState::Offered: return "offered";
        case UpdateState::Accepted: return "accepted";
        case UpdateState::Refused: return "refused";
        case UpdateState::Receiving: return "receiving";
        case UpdateState::Writing: return "writing";
        case UpdateState::Failed: return "failed";
        case UpdateState::Trial: return "trial";
        default: return "none";
    }
}

// ---- Knuth-Morris-Pratt ------------------------------------------------------

void TextFinder::begin(const char *text) {
    snprintf(text_, sizeof(text_), "%s", text);
    length_ = strlen(text_);
    at_ = 0;
    found_ = length_ == 0;
    size_t same = 0;
    for (size_t i = 1; i < length_; ++i) {
        while (same > 0 && text_[i] != text_[same]) same = back_[same - 1];
        if (text_[i] == text_[same]) ++same;
        back_[i] = static_cast<uint8_t>(same);
    }
}

void TextFinder::read(const char *data, size_t size) {
    for (; size > 0 && !found_; ++data, --size) {
        while (at_ > 0 && *data != text_[at_]) at_ = back_[at_ - 1];
        if (*data == text_[at_]) ++at_;
        found_ = at_ == length_;
    }
}

// ---- Steps -------------------------------------------------------------------

void FirmwareUpdate::begin(FirmwareSlot &slot, const char *version, bool trial) {
    std::lock_guard<std::mutex> guard(lock_);
    slot_ = &slot;
    state_ = UpdateView();
    if (!trial) return;
    state_.state = UpdateState::Trial;
    snprintf(state_.version, sizeof(state_.version), "%s", version);
}

void FirmwareUpdate::kept() {
    std::lock_guard<std::mutex> guard(lock_);
    if (state_.state == UpdateState::Trial) state_ = UpdateView();
}

void FirmwareUpdate::expire(uint32_t nowMs) {
    const uint32_t age = nowMs - sinceMs_;
    if ((state_.state == UpdateState::Offered && age >= OFFER_MS) || (state_.state == UpdateState::Accepted && age >= ACCEPTED_MS))
        state_ = UpdateView();
}

const char *FirmwareUpdate::offer(const char *version, const char *board, uint32_t bytes, const char *sha256, bool engineOff, uint32_t nowMs) {
    uint8_t unused[SHA256_BYTES];
    if (!goodVersion(version) || bytes == 0 || !hexBytes(sha256, unused, sizeof(unused))) return "request";
    if (strcmp(board, FIRMWARE_BOARD) != 0) return "board";
    std::lock_guard<std::mutex> guard(lock_);
    if (slot_ == nullptr || bytes > slot_->room()) return "large";
    if (!engineOff) return "engine";
    if (busy()) return "taken";
    state_ = UpdateView();
    snprintf(state_.version, sizeof(state_.version), "%s", version);
    state_.bytes = bytes;
    memcpy(sha256_, sha256, sizeof(sha256_));
    set(UpdateState::Offered, nowMs);
    return nullptr;
}

void FirmwareUpdate::cancel() {
    std::lock_guard<std::mutex> guard(lock_);
    if (!busy()) state_ = UpdateView();
}

void FirmwareUpdate::answer(bool install, uint32_t nowMs) {
    std::lock_guard<std::mutex> guard(lock_);
    expire(nowMs);
    if (state_.state == UpdateState::Offered) set(install ? UpdateState::Accepted : UpdateState::Refused, nowMs);
}

UpdateView FirmwareUpdate::view(uint32_t nowMs) {
    std::lock_guard<std::mutex> guard(lock_);
    expire(nowMs);
    return state_;
}

bool FirmwareUpdate::expected(char (&sha256)[SHA256_TEXT], uint32_t nowMs) {
    std::lock_guard<std::mutex> guard(lock_);
    expire(nowMs);
    memcpy(sha256, sha256_, sizeof(sha256_));
    return state_.state == UpdateState::Accepted;
}

const char *FirmwareUpdate::receive(HttpExchange &http, bool (*engineOff)(void *), void *context, uint32_t nowMs) {
    {
        std::lock_guard<std::mutex> guard(lock_);
        expire(nowMs);
        if (state_.state != UpdateState::Accepted) return "confirm";
        if (http.bodySize() != state_.bytes) return "request";
        set(UpdateState::Receiving, nowMs); // from here on nobody else changes it
    }
    char *program = slot_->hold(state_.bytes);
    const char *word = program == nullptr ? "large" : receiveAll(http, program, engineOff, context);
    if (word == nullptr) {
        {
            std::lock_guard<std::mutex> guard(lock_);
            set(UpdateState::Writing, nowMs);
        }
        if (!slot_->install(state_.bytes)) word = "damaged";
    }
    if (program != nullptr) slot_->letGo();
    if (word != nullptr) {
        std::lock_guard<std::mutex> guard(lock_);
        set(UpdateState::Failed, nowMs);
    }
    return word;
}

// nullptr: all of it is here, whole, and it is the announced one.
const char *FirmwareUpdate::receiveAll(HttpExchange &http, char *program, bool (*engineOff)(void *), void *context) {
    char identity[80];
    snprintf(identity, sizeof(identity), "OCTAVIA3-DASH;board=%s;version=%s;", FIRMWARE_BOARD, state_.version);
    TextFinder finder;
    finder.begin(identity);
    Sha256 hash;
    for (uint32_t at = 0; at < state_.bytes;) {
        if (!engineOff(context)) return "engine";
        const uint32_t left = state_.bytes - at;
        const int got = http.read(program + at, left < PART ? left : PART);
        if (got < 1) return "damaged"; // the PC has left
        const size_t size = static_cast<size_t>(got);
        hash.update(program + at, size);
        finder.read(program + at, size);
        at += size;
        std::lock_guard<std::mutex> guard(lock_);
        state_.received = at;
    }
    uint8_t sum[SHA256_BYTES];
    char text[SHA256_TEXT];
    hash.finish(sum);
    hexText(sum, sizeof(sum), text);
    if (strcmp(text, sha256_) != 0) return "damaged";
    if (!finder.found()) return "board";
    return engineOff(context) ? nullptr : "engine";
}
