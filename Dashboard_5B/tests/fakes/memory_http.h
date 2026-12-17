// A request and its answer, in memory.
#pragma once
#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include "../../src/net/http_exchange.h"

struct MemoryHttp final : HttpExchange {
    std::string method_, target_, body; std::map<std::string, std::string> headers;
    size_t at = 0, cutAfter = SIZE_MAX, leavesAfter = SIZE_MAX; // the link breaks; the PC stops reading
    int code = 0, ends = 0, writes = 0; std::string type, answer; bool misuse = false;
    MemoryHttp(const char *m, const std::string &t, const std::string &b = "") : method_(m), target_(t), body(b) {}
    const char *method() override { return method_.c_str(); }
    const char *target() override { return target_.c_str(); }
    bool header(const char *name, char *out, size_t size) override {
        const auto it = headers.find(name); if (it == headers.end() || it->second.size() >= size) return false;
        strcpy(out, it->second.c_str()); return true;
    }
    uint32_t bodySize() override { return static_cast<uint32_t>(body.size()); }
    int read(char *out, size_t size) override {
        if (at >= cutAfter) return -1;
        const size_t part = std::min({size, body.size() - at, static_cast<size_t>(1460)}); // in packets
        memcpy(out, body.data() + at, part); at += part; return static_cast<int>(part);
    }
    bool begin(int c, const char *t) override { if (code != 0) misuse = true; code = c; type = t; return answer.size() < leavesAfter; }
    bool write(const void *data, size_t size) override {
        if (code == 0 || ends > 0 || size == 0) misuse = true;
        if (answer.size() >= leavesAfter) return false;
        ++writes; answer.append(static_cast<const char *>(data), size); return true;
    }
    void end() override { if (code == 0) misuse = true; ++ends; }
};
