// PC test: g++ -std=c++17 -Wall -Wextra tests/test_access.cpp src/net/access.cpp src/net/sha256.cpp -o test_access
// Not compiled by Arduino. The worked example is the one of pc_app/docs/NETWORK_EN.md, section 4.
#include "../src/net/access.h"
#include <cstdio>
#include <cstring>
#include <string>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)
static bool is(const char *got, const char *want) { return want == nullptr ? got == nullptr : got != nullptr && strcmp(got, want) == 0; }

static std::string sha(const std::string &text, size_t part) {
    Sha256 h; uint8_t out[32]; char hex[SHA256_TEXT];
    for (size_t i = 0; i < text.size(); i += part) h.update(text.data() + i, text.size() - i < part ? text.size() - i : part);
    h.finish(out); hexText(out, 32, hex); return hex;
}
static std::string mac(const std::string &key, const std::string &text) {
    uint8_t out[32]; char hex[SHA256_TEXT]; hmacSha256(reinterpret_cast<const uint8_t *>(key.data()), key.size(), text.data(), text.size(), out);
    hexText(out, 32, hex); return hex;
}

static void published_examples() { // FIPS 180-4 and RFC 4231
    for (size_t part : {1, 3, 63, 64, 65, 1000}) {
        CHECK(sha("", part) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
        CHECK(sha("abc", part) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        CHECK(sha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", part) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
        CHECK(sha(std::string(1000000, 'a'), part) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    }
    CHECK(mac(std::string(20, '\x0b'), "Hi There") == "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
    CHECK(mac("Jefe", "what do ya want for nothing?") == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    CHECK(mac(std::string(131, '\xaa'), "Test Using Larger Than Block-Size Key - Hash Key First") == "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
    uint8_t b[2] = {}; CHECK(hexBytes("0aff", b, 2) && b[0] == 10 && b[1] == 255);
    for (const char *bad : {"0af", "0afff", "0AFF", "0ag0", ""}) CHECK(!hexBytes(bad, b, 2));
}

constexpr char EMPTY[] = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
constexpr char PATH[] = "/v1/logs/LOG/20261216_115000.csv?from=4096";
constexpr char GOOD[] = "d89991491eedfbfb2b7020a78cb79038bb6895cf2aa86ab47c13c01e2e536ca3";
static uint8_t KEY[32];

static std::string sign(const char *method, const char *path, const char *count, const char *digest = EMPTY, const char *boot = "1234ABCD") {
    return mac(std::string(reinterpret_cast<char *>(KEY), 32), std::string(method) + "\n" + path + "\n" + boot + "\n" + count + "\n" + digest);
}

static void the_worked_example() {
    Access a; a.begin(0x1234ABCD, KEY);
    CHECK(is(a.boot(), "1234ABCD") && a.paired());
    CHECK(is(a.check("GET", PATH, "1765900000000", GOOD, EMPTY), nullptr));
    CHECK(a.lastCount() == 1765900000000ULL);
    CHECK(is(a.check("GET", PATH, "1765900000000", GOOD, EMPTY), "count")); // a copy of it is refused
    Access early; early.begin(0x5, KEY); CHECK(is(early.boot(), "00000005")); // always 8 digits
}

static void anything_changed_is_refused() {
    Access a; a.begin(0x1234ABCD, KEY);
    const char *count = "1765900000000";
    CHECK(is(a.check("POST", PATH, count, GOOD, EMPTY), "key"));
    CHECK(is(a.check("GET", "/v1/logs", count, GOOD, EMPTY), "key"));
    CHECK(is(a.check("GET", PATH, "1765900000001", GOOD, EMPTY), "key"));
    CHECK(is(a.check("GET", PATH, count, GOOD, GOOD), "key"));
    std::string other = GOOD; other[63] = '4'; CHECK(is(a.check("GET", PATH, count, other.c_str(), EMPTY), "key"));
    for (const char *bad : {"", "d899", "D89991491EEDFBFB2B7020A78CB79038BB6895CF2AA86AB47C13C01E2E536CA3"}) CHECK(is(a.check("GET", PATH, count, bad, EMPTY), "key"));
    // A count must be a number that fits, even when the signature is right for that text.
    for (const char *bad : {"", "-1", "+5", " 5", "5 ", "0x5", "5a", "99999999999999999999", "18446744073709551616", "000000000000000000000000000005"})
        CHECK(is(a.check("GET", PATH, bad, sign("GET", PATH, bad).c_str(), EMPTY), "key"));
    CHECK(a.lastCount() == 0); // a wrong request does not move the count
    CHECK(is(a.check("GET", PATH, "7", sign("GET", PATH, "7").c_str(), EMPTY), nullptr));
    CHECK(is(a.check("GET", PATH, "7", sign("GET", PATH, "7").c_str(), EMPTY), "count"));
    CHECK(is(a.check("GET", PATH, "6", sign("GET", PATH, "6").c_str(), EMPTY), "count"));
    CHECK(is(a.check("GET", PATH, "8", sign("GET", PATH, "8", EMPTY, "1234ABCE").c_str(), EMPTY), "key")); // of another start
    CHECK(is(a.check("GET", PATH, "8", sign("GET", PATH, "8").c_str(), EMPTY), nullptr) && a.lastCount() == 8);
    const std::string path(600, 'x'); CHECK(is(a.check("GET", path.c_str(), "9", sign("GET", path.c_str(), "9").c_str(), EMPTY), "key")); // too long
    a.begin(0x1234ABCD, nullptr); CHECK(!a.paired() && is(a.check("GET", PATH, count, GOOD, EMPTY), "key"));
    const uint8_t zero[32] = {}; a.begin(1, nullptr);                        // without a PC not even the key of zeros works
    const std::string z = mac(std::string(reinterpret_cast<const char *>(zero), 32), std::string("GET\n") + PATH + "\n00000001\n5\n" + EMPTY);
    CHECK(is(a.check("GET", PATH, "5", z.c_str(), EMPTY), "key"));
}

static void pairing() {
    Access a; a.begin(0x1234ABCD, nullptr);
    char code[7]; uint32_t left = 0; uint8_t other[32]; memset(other, 0xC3, 32);
    CHECK(!a.pairingOpen(0) && !a.pairing(0, code, left) && is(a.pair("000000", KEY, 0), "closed") && is(a.pair("", KEY, 0), "closed"));
    a.openPairing(4000000042u, 1000);                                        // the last six digits, with zeros in front
    CHECK(a.pairing(1000, code, left) && is(code, "000042") && left == 120000);
    CHECK(a.pairing(120999, code, left) && left == 1);
    CHECK(!a.pairing(121000, code, left) && is(a.pair("000042", KEY, 121000), "closed"));
    a.openPairing(123456, UINT32_MAX - 10);                                  // over the end of the milliseconds
    for (const char *bad : {"", "12345", "1234567", "12345a"}) CHECK(is(a.pair(bad, KEY, 5), "code"));
    CHECK(is(a.pair("123456", KEY, 5), nullptr) && a.paired() && !a.pairingOpen(5));
    CHECK(is(a.pair("123456", KEY, 6), "closed"));                           // a code is good once
    CHECK(is(a.check("GET", PATH, "1765900000000", GOOD, EMPTY), nullptr));  // the new key works at once
    a.openPairing(654321, 0);
    for (int i = 0; i < 5; ++i) CHECK(is(a.pair("111111", other, 1), "code"));
    CHECK(is(a.pair("654321", other, 1), "closed") && !a.pairingOpen(1));    // closed after 5 tries
    CHECK(is(a.check("GET", PATH, "1765900000001", sign("GET", PATH, "1765900000001").c_str(), EMPTY), nullptr)); // the old PC still works
    a.openPairing(654321, 0); CHECK(is(a.pair("654321", other, 1), nullptr)); // a new PC replaces the old one
    CHECK(is(a.check("GET", PATH, "1765900000002", sign("GET", PATH, "1765900000002").c_str(), EMPTY), "key"));
    a.openPairing(1, 0); a.closePairing(); CHECK(!a.pairingOpen(1) && is(a.pair("000001", other, 1), "closed"));
    a.forget(); CHECK(!a.paired());
}

int main() {
    for (int i = 0; i < 32; ++i) KEY[i] = static_cast<uint8_t>(i);
    published_examples(); the_worked_example(); anything_changed_is_refused(); pairing();
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
