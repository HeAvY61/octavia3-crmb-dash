#pragma once

#include <stddef.h>
#include <stdint.h>

// One request and its answer. On the board: src/net/server.cpp; in the tests: memory or a socket.
class HttpExchange {
public:
    virtual const char *method() = 0; // "GET"
    virtual const char *target() = 0; // the address with its query, as it was sent
    virtual bool header(const char *name, char *out, size_t size) = 0; // false: missing or too long
    virtual uint32_t bodySize() = 0;
    virtual int read(char *out, size_t size) = 0; // the next part of the body; under 1: the link broke
    virtual bool begin(int code, const char *type) = 0;
    virtual bool write(const void *data, size_t size) = 0; // false: the PC has left
    virtual void end() = 0;

protected:
    ~HttpExchange() = default;
};
