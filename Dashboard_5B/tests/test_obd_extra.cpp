// PC test: g++ -std=c++17 -Wall -Wextra tests/test_obd_extra.cpp src/obd_extra.cpp -o test_obd_extra
#include "../src/obd_extra.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static void set(ObdExtraData &d, std::initializer_list<uint8_t> bytes) {
    d = ObdExtraData(); for (uint8_t b : bytes) d.data[d.length++] = b;
}
static ObdExtraData &at(ObdExtraData *all, ObdExtra e) { return all[static_cast<uint8_t>(e)]; }
static bool is(const ObdExtraData *all, const char *name, double want) {
    for (uint8_t i = 0; i < EXTRA_VALUE_COUNT; ++i) {
        float v = 0;
        if (!strcmp(extraValueName(i), name)) return extraValue(i, all, v) && std::fabs(v - want) < 0.006;
    }
    return false;
}
static int count(const ObdExtraData *all) { int n = 0; float v; for (uint8_t i = 0; i < EXTRA_VALUE_COUNT; ++i) n += extraValue(i, all, v); return n; }

static void nothing_without_an_answer() {
    ObdExtraData all[OBD_EXTRA_COUNT]; CHECK(count(all) == 0);
    CHECK(extraRegenSignal(at(all, ObdExtra::Aftertreatment)) == DpfRegenSignal::Unknown);
    for (auto &d : all) { memset(d.data, 0xFF, sizeof(d.data)); d.length = 18; }   // unknown format
    CHECK(count(all) == 0); CHECK(extraRegenSignal(at(all, ObdExtra::Aftertreatment)) == DpfRegenSignal::Unknown);
}
static void every_formula() {
    ObdExtraData all[OBD_EXTRA_COUNT];
    set(at(all, ObdExtra::AirFlow), {0x04,0xD2});      CHECK(is(all, "debit_aer_g_s", 12.34)); { float g = 0; CHECK(extraAirFlow(all, g) && std::fabs(g - 12.34f) < 0.001f); }
    set(at(all, ObdExtra::RailPressure), {0x0B,0xB8}); CHECK(is(all, "presiune_rampa_bar", 300)); // 30000 kPa
    set(at(all, ObdExtra::AmbientTemp), {0x1E});       CHECK(is(all, "aer_exterior_C", -10)); { float c = 0; CHECK(extraAmbientAir(all, c) && c == -10.0f); }
    set(at(all, ObdExtra::Pedal), {0xFF});             CHECK(is(all, "pedala_pct", 100));
    CHECK(count(all) == 4);
    set(at(all, ObdExtra::Egr), {0x03,0x80,0x33,0,0,0,0});
    CHECK(is(all, "egr_cerut_pct", 50.196)); CHECK(is(all, "egr_masurat_pct", 20)); CHECK(count(all) == 6);
    set(at(all, ObdExtra::Egr), {0x01,0x80,0x33,0,0,0,0}); CHECK(!is(all, "egr_masurat_pct", 20)); CHECK(count(all) == 5);
    set(at(all, ObdExtra::ChargeAir), {0x03,0x46,0x3C,0,0});
    CHECK(is(all, "aer_racit_1_C", 30)); CHECK(is(all, "aer_racit_2_C", 20)); CHECK(count(all) == 7);
}
static void aftertreatment_status() {
    ObdExtraData all[OBD_EXTRA_COUNT]; ObdExtraData &d = at(all, ObdExtra::Aftertreatment);
    set(d, {0x73,0x03,0x80,0x01,0x68,0x01,0x2C});
    CHECK(is(all, "ecu_regenerare_activa", 1)); CHECK(is(all, "ecu_regenerare_tip", 1)); CHECK(is(all, "ecu_regenerare_prag_pct", 50.196));
    CHECK(is(all, "ecu_regenerare_interval_min", 360)); CHECK(is(all, "ecu_regenerare_interval_km", 300));
    CHECK(extraRegenSignal(d) == DpfRegenSignal::On);
    set(d, {0x73,0x02,0x80,0x01,0x68,0x01,0x2C}); CHECK(extraRegenSignal(d) == DpfRegenSignal::Off); CHECK(is(all, "ecu_regenerare_activa", 0));
    set(d, {0x70,0x03,0x80,0x01,0x68,0x01,0x2C}); CHECK(extraRegenSignal(d) == DpfRegenSignal::Unknown); CHECK(count(all) == 3); // not offered
    set(d, {0x73,0x03,0x80}); CHECK(extraRegenSignal(d) == DpfRegenSignal::Unknown); CHECK(count(all) == 0);
}
// V12.9, for the estimated consumption. 01 4F: the largest lambda, 0 = the usual 2.
static void lambda_with_its_scale() {
    ObdExtraData all[OBD_EXTRA_COUNT]; float l = 0; bool full = true;
    ObdExtraData &ratio = at(all, ObdExtra::Lambda), &scale = at(all, ObdExtra::LambdaScale);
    CHECK(!extraLambda(all, l, full));
    set(ratio, {0x80,0x00,0x80,0x00}); CHECK(!extraLambda(all, l, full));       // scale not known yet
    set(scale, {0x00,0,0,0}); CHECK(extraLambda(all, l, full) && !full && std::fabs(l - 1.0f) < 0.001f);
    set(scale, {0x08,0,0,0}); CHECK(extraLambda(all, l, full) && !full && std::fabs(l - 4.0f) < 0.001f);
    set(ratio, {0xFF,0xFF,0x80,0x00}); CHECK(extraLambda(all, l, full) && full && std::fabs(l - 8.0f) < 0.001f);
    set(ratio, {0x80,0x00}); CHECK(!extraLambda(all, l, full)); set(ratio, {0x80,0,0,0}); set(scale, {2}); CHECK(!extraLambda(all, l, full));
    // V13.7: the 1.6 TDI of 2026-12-17 has 01 24 in place of 01 34, with the same scale in 01 4F.
    set(ratio, {}); set(scale, {0x20,0,0,0}); ObdExtraData &other = at(all, ObdExtra::LambdaVoltage);
    CHECK(!extraLambda(all, l, full) && lambdaSource(all) == ObdExtra::Lambda); set(other, {0x10,0x00,0x80,0x00});
    CHECK(extraLambda(all, l, full) && !full && std::fabs(l - 2.0f) < 0.001f && lambdaSource(all) == ObdExtra::LambdaVoltage);
    set(other, {0xFF,0xFF,0,0}); CHECK(extraLambda(all, l, full) && full);
    set(ratio, {0x08,0,0,0}); CHECK(extraLambda(all, l, full) && std::fabs(l - 1.0f) < 0.001f && lambdaSource(all) == ObdExtra::Lambda);
    CHECK(count(all) == 0);                                                    // no new decoded column in the log
}
// V13.3, the study values: read rarely and written to the log only.
static void study_values() {
    ObdExtraData all[OBD_EXTRA_COUNT];
    set(at(all, ObdExtra::ThrottleAsked), {0x80}); CHECK(is(all, "clapeta_ceruta_pct", 50.196));
    set(at(all, ObdExtra::Throttle), {0x33});      CHECK(is(all, "clapeta_pct", 20));
    set(at(all, ObdExtra::RunTime), {0x01,0x2C});  CHECK(is(all, "timp_de_la_pornire_s", 300));
    set(at(all, ObdExtra::ClearedKm), {0xFF,0xFF}); CHECK(is(all, "km_de_la_stergere_erori", 65535));
    set(at(all, ObdExtra::ClearedWarmUps), {0x07}); CHECK(is(all, "incalziri_de_la_stergere_erori", 7));
    set(at(all, ObdExtra::WarningKm), {0,0});      CHECK(is(all, "km_cu_martor_aprins", 0)); CHECK(count(all) == 6);
    set(at(all, ObdExtra::Coolant2), {0x03,0x7A,0x50}); CHECK(is(all, "lichid_racire_2_C", 40));
    set(at(all, ObdExtra::Coolant2), {0x01,0x7A,0x50}); CHECK(count(all) == 6);    // the second sensor not offered
}
static void names_are_different() {
    for (uint8_t i = 0; i < EXTRA_VALUE_COUNT; ++i) for (uint8_t j = 0; j < i; ++j) CHECK(strcmp(extraValueName(i), extraValueName(j)));
}
int main() {
    nothing_without_an_answer(); every_formula(); aftertreatment_status(); lambda_with_its_scale(); study_values(); names_are_different();
    printf("obd_extra: %d checks, %d failures\n", checks, failures); return failures != 0;
}
