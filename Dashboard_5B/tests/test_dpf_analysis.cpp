// PC tests: g++ -std=c++17 -Wall -Wextra tests/test_dpf_analysis.cpp src/dpf_analysis.cpp src/ui_text.cpp -o test_dpf
// The tests/ folder is not compiled by Arduino. The limits come from docs/en/PARAMETERS.md.
#include "../src/dpf_analysis.h"
#include "../src/ui_text.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static ObdReading val(float v, bool standard = true) {
    ObdReading r; r.value = v; r.state = ObdState::Value; r.standard = standard; return r;
}
static ObdReading miss(ObdState s) { ObdReading r; r.state = s; return r; }

// Warm engine at idle, clean filter: all values within limits.
static DpfInput good() {
    DpfInput in;
    in.at(DpfRow::SootCalculated) = val(12);
    in.at(DpfRow::SootMeasured) = val(11);
    in.at(DpfRow::AshMass) = val(30);
    in.at(DpfRow::Pressure) = val(8);
    in.at(DpfRow::Offset) = val(0.5f);
    in.at(DpfRow::Distance) = val(250);
    in.at(DpfRow::Lock) = val(0);
    in.at(DpfRow::Egt1) = val(250);
    in.at(DpfRow::Egt3) = val(220);
    in.at(DpfRow::Egt4) = val(200);
    in.rpm = val(800);
    return in;
}
static DpfInput with(DpfRow row, float v, float rpm = 800) {
    DpfInput in = good(); in.at(row) = val(v); in.rpm = val(rpm); return in;
}
static DpfLevel level(const DpfInput &in) { return analyzeDpf(in).level; }
static bool says(const DpfAnalysis &a, const char *text) {
    return strstr(romanianText(a.lines[0]), text) != nullptr || strstr(romanianText(a.lines[1]), text) != nullptr;
}
static DpfLevel levelOf(DpfLimit l) {
    switch (l) {
        case DpfLimit::Red: return DpfLevel::Critical;
        case DpfLimit::Orange: return DpfLevel::RegenNeeded;
        case DpfLimit::Amber: case DpfLimit::Suspect: return DpfLevel::Attention;
        default: return DpfLevel::Ok;
    }
}
// One row changed on top of the good values: the row state and the verdict.
static void boundary(DpfRow row, float v, DpfLimit limit, DpfLevel expected, float rpm = 800, int line = 0) {
    DpfInput in = with(row, v, rpm);
    if (row == DpfRow::SootCalculated) in.at(DpfRow::SootMeasured) = val(v > 24 ? 24 : v); // no other reasons
    if (row == DpfRow::SootMeasured) in.at(DpfRow::SootCalculated) = val(v > 22 ? 22 : v < 0 ? 4 : v);
    const DpfAnalysis a = analyzeDpf(in);
    ++checks;
    if (a.row(row) != limit || a.level != expected) {
        ++failures;
        printf("FAIL line %d: row %d value %.2f -> row %d (expected %d), level %d (expected %d)\n", line,
               static_cast<int>(row), static_cast<double>(v), static_cast<int>(a.row(row)), static_cast<int>(limit),
               static_cast<int>(a.level), static_cast<int>(expected));
    }
}
#define B(row, v, limit, lvl, ...) boundary(DpfRow::row, v, DpfLimit::limit, DpfLevel::lvl, ##__VA_ARGS__)

static void good_is_green() {
    const DpfAnalysis a = analyzeDpf(good());
    CHECK(a.level == DpfLevel::Ok && !strcmp(a.headline, "DPF is fine"));
    CHECK(a.available == 10 && a.total == 10 && !a.unconfirmed);
    for (uint8_t i = 0; i < DPF_ROW_COUNT; ++i)
        CHECK(a.rows[i] == (i == static_cast<uint8_t>(DpfRow::Distance) ? DpfLimit::Neutral : DpfLimit::Normal));
}
static void every_boundary() {
    B(SootCalculated, 22.9f, Normal, Ok);          B(SootCalculated, 23, Amber, Attention);
    B(SootCalculated, 23.9f, Amber, Attention);    B(SootCalculated, 24, Orange, RegenNeeded);
    B(SootCalculated, 29.9f, Orange, RegenNeeded); B(SootCalculated, 30, Red, Critical);
    B(SootCalculated, 45, Red, Critical);          B(SootCalculated, 0, Normal, Ok);
    // The colour matches the number shown, with one decimal.
    B(SootCalculated, 22.96f, Amber, Attention);   B(SootCalculated, 23.94f, Amber, Attention);
    B(SootCalculated, 23.96f, Orange, RegenNeeded); B(SootCalculated, 29.96f, Red, Critical);
    B(SootMeasured, -5, Normal, Ok);               B(SootMeasured, 24, Normal, Ok);
    B(SootMeasured, 24.1f, Amber, Attention);      B(SootMeasured, 30, Amber, Attention);
    B(SootMeasured, 30.1f, Red, Critical);
    B(AshMass, 0, Normal, Ok);                     B(AshMass, 65, Normal, Ok);
    B(AshMass, 65.1f, Amber, Attention);           B(AshMass, 80, Amber, Attention);
    B(AshMass, 80.1f, Red, Critical);
    // Idle: 1...1000 rpm
    B(Pressure, 2.9f, Neutral, Ok);                B(Pressure, 3, Normal, Ok);
    B(Pressure, 12, Normal, Ok);                   B(Pressure, 12.1f, Amber, Attention);
    B(Pressure, 25, Amber, Attention);             B(Pressure, 25.1f, Red, Critical);
    B(Pressure, 25.1f, Red, Critical, 1);          B(Pressure, 25.1f, Red, Critical, 1000);
    // Load: above 1000 rpm; a low value is not a fault
    B(Pressure, 25.1f, Normal, Ok, 1001);          B(Pressure, 0, Normal, Ok, 2000);
    B(Pressure, 150, Normal, Ok, 2000);            B(Pressure, 150.1f, Amber, Attention, 2000);
    B(Pressure, 250, Amber, Attention, 2000);      B(Pressure, 250.1f, Red, Critical, 2000);
    B(Pressure, 300, Neutral, Ok, 0);              // engine off
    B(Offset, 3, Normal, Ok);                      B(Offset, -3, Normal, Ok);
    B(Offset, 3.1f, Amber, Attention);             B(Offset, -3.1f, Amber, Attention);
    B(Offset, 10, Amber, Attention);               B(Offset, -10, Amber, Attention);
    B(Offset, 10.1f, Red, Critical);               B(Offset, -10.1f, Red, Critical);
    B(Distance, 0, Neutral, Ok);                   B(Distance, 5000, Neutral, Ok);
    B(Lock, 0, Normal, Ok);                        B(Lock, 1, Amber, Attention);
    B(Lock, 255, Amber, Attention);
    B(Egt1, 800, Normal, Ok);                      B(Egt1, 801, Amber, Attention);
    B(Egt1, 850, Amber, Attention);                B(Egt1, 851, Red, Critical);
    B(Egt1, 929, Red, Critical);                   B(Egt1, 930, Suspect, Attention);
    B(Egt1, 931, Red, Critical);                   B(Egt1, 1100, Red, Critical);
    B(Egt1, 1101, Suspect, Attention);
    B(Egt1, -40, Suspect, Attention);              B(Egt1, -39, Normal, Ok);
    B(Egt1, -270, Suspect, Attention);             B(Egt1, 6000, Suspect, Attention);
    B(Egt3, 650, Normal, Ok);                      B(Egt3, 651, Amber, Attention);
    B(Egt3, 750, Amber, Attention);                B(Egt3, 751, Red, Critical);
    B(Egt3, 929, Red, Critical);                   B(Egt3, 930, Suspect, Attention);
    B(Egt3, 931, Red, Critical);                   B(Egt3, 1100, Red, Critical);
    B(Egt3, 1101, Suspect, Attention);
    B(Egt3, -40, Suspect, Attention);
    B(Egt4, 750, Normal, Ok);                      B(Egt4, 751, Amber, Attention);
    B(Egt4, 800, Amber, Attention);                B(Egt4, 801, Red, Critical);
    B(Egt4, 929, Red, Critical);                   B(Egt4, 930, Suspect, Attention);
    B(Egt4, 931, Red, Critical);                   B(Egt4, 1100, Red, Critical);
    B(Egt4, 1101, Suspect, Attention);
    B(Egt4, -40, Suspect, Attention);
}
static void soot_rules() {
    DpfAnalysis a = analyzeDpf(with(DpfRow::SootCalculated, 26));
    CHECK(a.level == DpfLevel::RegenNeeded && says(a, "Mers constant extraurban, fara opriri"));
    a = analyzeDpf(with(DpfRow::SootCalculated, 30));
    CHECK(says(a, "blocata") && says(a, "service") && !says(a, "incendiu"));
    CHECK(!says(analyzeDpf(with(DpfRow::SootCalculated, 40)), "incendiu"));
    DpfInput in = with(DpfRow::SootCalculated, 40.1f);
    in.at(DpfRow::AshMass) = val(90); in.at(DpfRow::Egt4) = val(850); // other red reasons do not hide the advice
    a = analyzeDpf(in);
    CHECK(says(a, "incendiu") && says(a, "nu forta regenerarea") && says(a, "demontat si curatat"));
    // V12.8: the measured soot is normally about twice the calculated one on this engine
    // (13.75 / 6.76 g and 20.6 / 9.6 g), so the difference alone is not a warning.
    for (const float *pair : {(const float[]){6.76f, 13.75f}, (const float[]){9.6f, 20.6f}, (const float[]){12, 1.9f}}) {
        in = with(DpfRow::SootCalculated, pair[0]); in.at(DpfRow::SootMeasured) = val(pair[1]);
        a = analyzeDpf(in);
        CHECK(a.level == DpfLevel::Ok && a.row(DpfRow::SootMeasured) == DpfLimit::Normal);
    }
    in.at(DpfRow::SootMeasured) = val(22.1f);
    in.at(DpfRow::SootCalculated) = miss(ObdState::NoReply);
    CHECK(level(in) == DpfLevel::Unknown); // nothing to compare with
    in.at(DpfRow::SootMeasured) = val(25);
    a = analyzeDpf(in);
    CHECK(a.level == DpfLevel::Attention && !says(a, "calculata"));
}
// V12.8: the pressure from 22 14F5 is asked rarely, so it is judged with the rpm at which it
// was read. The idle limit of 12 hPa is for the real idle: at 900-1000 rpm a good filter
// already has more (measured: 10 hPa at 770 rpm, 17-19 at 1040).
static void pressure_is_judged_at_its_own_rpm() {
    DpfInput in = with(DpfRow::Pressure, 42, 800);               // read at 2000 rpm, now at idle
    CHECK(analyzeDpf(in).row(DpfRow::Pressure) == DpfLimit::Red); // without its own rpm, as before
    in.pressureRpm = val(2000);
    CHECK(analyzeDpf(in).row(DpfRow::Pressure) == DpfLimit::Normal && level(in) == DpfLevel::Ok);
    in = with(DpfRow::Pressure, 26, 2000); in.pressureRpm = val(800);
    const DpfAnalysis a = analyzeDpf(in);
    CHECK(a.level == DpfLevel::Critical && says(a, "la ralanti"));
    in.pressureRpm = val(0);
    CHECK(analyzeDpf(in).row(DpfRow::Pressure) == DpfLimit::Neutral);
    B(Pressure, 12.1f, Amber, Attention, 850);  B(Pressure, 19, Normal, Ok, 851);
    B(Pressure, 25, Normal, Ok, 1000);
}
static void distance_never_alone() {
    DpfInput in = with(DpfRow::Distance, 119);
    in.at(DpfRow::SootCalculated) = val(19.9f); in.at(DpfRow::SootMeasured) = val(19);
    CHECK(level(in) == DpfLevel::Ok);
    in.at(DpfRow::SootCalculated) = val(20);
    const DpfAnalysis a = analyzeDpf(in);
    CHECK(a.level == DpfLevel::Attention && says(a, "se incarca repede"));
    CHECK(a.row(DpfRow::Distance) == DpfLimit::Neutral);
    in.at(DpfRow::Distance) = val(120);
    CHECK(level(in) == DpfLevel::Ok);
    in.at(DpfRow::Distance) = miss(ObdState::Waiting);
    CHECK(level(in) == DpfLevel::Ok);
}
static void lock_with_soot() {
    DpfInput in = with(DpfRow::Lock, 3);
    in.at(DpfRow::SootCalculated) = val(23.9f); in.at(DpfRow::SootMeasured) = val(22);
    CHECK(level(in) == DpfLevel::Attention);
    in.at(DpfRow::SootCalculated) = val(24);
    const DpfAnalysis a = analyzeDpf(in);
    CHECK(a.level == DpfLevel::Critical && says(a, "Regenerare blocata"));
    CHECK(a.row(DpfRow::Lock) == DpfLimit::Amber); // the meaning of the code has not been verified
}
static void regeneration_in_progress() {
    DpfInput in = good();
    in.at(DpfRow::Egt3) = val(550); in.at(DpfRow::Egt4) = val(500);
    const DpfAnalysis a = analyzeDpf(in);
    CHECK(a.level == DpfLevel::RegenActive && strstr(romanianText(a.headline), "probabil") && says(a, "Nu opri motorul"));
    in.at(DpfRow::Egt3) = val(549); CHECK(level(in) == DpfLevel::Ok);
    in.at(DpfRow::Egt3) = val(550); in.at(DpfRow::Egt4) = val(499); CHECK(level(in) == DpfLevel::Ok);
    in.at(DpfRow::Egt4) = val(930); CHECK(level(in) == DpfLevel::Attention); // faulty sensor, not a regeneration
    in.at(DpfRow::Egt4) = val(620); in.at(DpfRow::Egt3) = val(930); CHECK(level(in) == DpfLevel::Attention);
    in.at(DpfRow::Egt3) = miss(ObdState::NoReply); CHECK(level(in) == DpfLevel::Ok);
    in.at(DpfRow::Egt3) = val(700); CHECK(level(in) == DpfLevel::RegenActive); // above the EGT 3 yellow
    in.at(DpfRow::SootCalculated) = val(26); CHECK(level(in) == DpfLevel::RegenActive); // above orange
    in.at(DpfRow::Lock) = val(2); CHECK(level(in) == DpfLevel::Critical);
    in.at(DpfRow::Lock) = val(0); in.at(DpfRow::SootCalculated) = val(31); CHECK(level(in) == DpfLevel::Critical);
}
// V12.9: 01 8B was checked on the car during a real regeneration, so it is believed from the
// first answer, also with a cold exhaust. EGT 3 never reached 550 C in that regeneration.
static void regeneration_told_by_the_ecu() {
    DpfInput in = good();
    in.ecuRegen = DpfRegenSignal::On;
    DpfAnalysis a = analyzeDpf(in);
    CHECK(a.level == DpfLevel::RegenActive && !strcmp(a.headline, "Regeneration running") && says(a, "Anuntata de ECU"));
    in.at(DpfRow::SootCalculated) = val(26); CHECK(level(in) == DpfLevel::RegenActive);
    in.at(DpfRow::Egt3) = val(340); in.at(DpfRow::Egt4) = val(572); CHECK(level(in) == DpfLevel::RegenActive);
    in.rpm = val(0); CHECK(level(in) == DpfLevel::RegenNeeded);   // engine stopped: the bit stays on for a while
    in.rpm = val(800); in.at(DpfRow::Egt3) = val(600); in.at(DpfRow::Egt4) = val(620);
    a = analyzeDpf(in);
    CHECK(a.level == DpfLevel::RegenActive && !strcmp(a.headline, "Regeneration running") && says(a, "Confirmat de ECU"));
    in.ecuRegen = DpfRegenSignal::Off;
    a = analyzeDpf(in);
    CHECK(a.level == DpfLevel::RegenActive && strstr(romanianText(a.headline), "probabil") && says(a, "nu confirma"));
    in.ecuRegen = DpfRegenSignal::On; in.at(DpfRow::Lock) = val(2);
    CHECK(level(in) == DpfLevel::Critical && !strcmp(analyzeDpf(in).headline, "Critical"));
}
// In the same regeneration the pressure at idle was 27-30 hPa: ~980 rpm and gas at 570 C. The
// idle limits of the guide are for a filter that is not regenerating. The load ones stay.
static void idle_pressure_limits_need_a_cool_filter() {
    DpfInput in = with(DpfRow::Pressure, 29, 980); CHECK(level(in) == DpfLevel::Critical);
    in.ecuRegen = DpfRegenSignal::On;
    CHECK(analyzeDpf(in).row(DpfRow::Pressure) == DpfLimit::Neutral && level(in) == DpfLevel::RegenActive);
    in.ecuRegen = DpfRegenSignal::Off; in.at(DpfRow::Egt4) = val(572);   // just after it: still hot
    CHECK(analyzeDpf(in).row(DpfRow::Pressure) == DpfLimit::Neutral && level(in) == DpfLevel::Ok);
    in.at(DpfRow::Egt4) = val(930); CHECK(analyzeDpf(in).row(DpfRow::Pressure) == DpfLimit::Red); // a broken sensor proves nothing
    in.at(DpfRow::Egt4) = val(399); CHECK(level(in) == DpfLevel::Critical);
    in.at(DpfRow::Egt3) = val(400); CHECK(level(in) == DpfLevel::Ok);
    in = with(DpfRow::Pressure, 251, 4200); in.ecuRegen = DpfRegenSignal::On; CHECK(level(in) == DpfLevel::Critical);
}
static void insufficient_data() {
    DpfInput in = good();
    in.at(DpfRow::SootCalculated) = miss(ObdState::Unsupported);
    DpfAnalysis a = analyzeDpf(in);
    CHECK(a.level == DpfLevel::Unknown && !strcmp(a.headline, "Not enough data") && a.available == 9 && a.total == 10);
    in.at(DpfRow::AshMass) = val(90); CHECK(level(in) == DpfLevel::Critical); // the red found is announced
    in.at(DpfRow::AshMass) = val(70); CHECK(level(in) == DpfLevel::Attention);
    DpfInput few; // all Waiting
    a = analyzeDpf(few);
    CHECK(a.level == DpfLevel::Unknown && a.available == 0 && a.total == 10 && !a.unconfirmed);
    few.at(DpfRow::SootCalculated) = val(10); few.at(DpfRow::SootMeasured) = val(9);
    CHECK(level(few) == DpfLevel::Unknown);
    few.at(DpfRow::AshMass) = val(20, false);
    a = analyzeDpf(few);
    CHECK(a.level == DpfLevel::Ok && a.available == 3 && a.unconfirmed);
    few.at(DpfRow::Offset) = miss(ObdState::NoIdentifier);
    CHECK(analyzeDpf(few).total == 9);
    few.at(DpfRow::SootCalculated) = val(NAN); // NaN is not a value
    a = analyzeDpf(few);
    CHECK(a.level == DpfLevel::Unknown && a.row(DpfRow::SootCalculated) == DpfLimit::Missing && a.available == 2);
}
static void pressure_needs_rpm() {
    DpfInput in = with(DpfRow::Pressure, 300);
    in.rpm = miss(ObdState::Waiting);
    const DpfAnalysis a = analyzeDpf(in);
    CHECK(a.level == DpfLevel::Ok && a.row(DpfRow::Pressure) == DpfLimit::Neutral);
}
static void two_reasons_in_order() {
    DpfInput in = good();
    in.at(DpfRow::AshMass) = val(90); in.at(DpfRow::Offset) = val(12); in.at(DpfRow::Egt3) = val(800);
    const DpfAnalysis a = analyzeDpf(in);
    CHECK(strstr(a.lines[0], "Sensor 3") && strstr(a.lines[1], "Ash"));
}
static void display_rounding() {
    CHECK(dpfDisplayValue(DpfRow::SootMeasured, -0.04f) == 0.0f && !std::signbit(dpfDisplayValue(DpfRow::SootMeasured, -0.04f)));
    CHECK(std::fabs(dpfDisplayValue(DpfRow::SootMeasured, -5.26f) + 5.3f) < 0.001f);
    CHECK(dpfDisplayValue(DpfRow::Egt1, 849.6f) == 850.0f);
}
// All combinations: the verdict is never milder than a coloured row, is
// not green without data and does not recommend a forced regeneration.
static void verdict_never_milder_than_rows() {
    const float soot[] = {NAN, 10, 21, 23.5f, 26, 33, 42}, measured[] = {NAN, -6, 12, 25, 31};
    const float ash[] = {NAN, 30, 70, 85}, pressure[] = {NAN, 8, 20, 260}, rpm[] = {NAN, 0, 800, 2500};
    const float offset[] = {NAN, 5, -12}, egt[] = {NAN, 200, 600, 700, 820, 940}, lock[] = {NAN, 0, 4};
    long cases = 0, milder = 0, badGreen = 0, forced = 0, empty = 0;
    const auto r = [](float v) { return std::isnan(v) ? miss(ObdState::Waiting) : val(v); };
    for (float s : soot) for (float m : measured) for (float a : ash) for (float p : pressure) for (float n : rpm)
    for (float o : offset) for (float e1 : egt) for (float e3 : egt) for (float e4 : egt) for (float l : lock)
    for (float d : {50.0f, 300.0f}) {
        DpfInput in;
        in.at(DpfRow::SootCalculated) = r(s); in.at(DpfRow::SootMeasured) = r(m); in.at(DpfRow::AshMass) = r(a);
        in.at(DpfRow::Pressure) = r(p); in.rpm = r(n); in.at(DpfRow::Offset) = r(o); in.at(DpfRow::Distance) = r(d);
        in.at(DpfRow::Lock) = r(l); in.at(DpfRow::Egt1) = r(e1); in.at(DpfRow::Egt3) = r(e3); in.at(DpfRow::Egt4) = r(e4);
        const DpfAnalysis x = analyzeDpf(in);
        ++cases;
        for (DpfLimit row : x.rows) milder += levelOf(row) > x.level;
        badGreen += x.level == DpfLevel::Ok && (std::isnan(s) || s >= 23 || x.available < 3);
        forced += says(x, "fort") && !says(x, "nu forta");
        empty += x.lines[0][0] == '\0' || x.headline[0] == '\0';
    }
    printf("   %ld combinations\n", cases);
    CHECK(milder == 0); CHECK(badGreen == 0); CHECK(forced == 0); CHECK(empty == 0);
}

// "Date insuficiente" (insufficient data) means here that the calculated soot is missing.
static DpfAnalysis fake(DpfLevel l) {
    DpfAnalysis a; a.level = l;
    if (l != DpfLevel::Unknown) a.rows[static_cast<int>(DpfRow::SootCalculated)] = DpfLimit::Normal;
    return a;
}
static void filter_holds() {
    for (uint32_t t0 : {1000u, 0xFFFFFF00u}) { // also when millis() wraps back to zero
        DpfVerdictFilter f;
        CHECK(f.update(fake(DpfLevel::Ok), t0).level == DpfLevel::Ok);
        CHECK(f.update(fake(DpfLevel::Attention), t0 + 500).level == DpfLevel::Ok);
        CHECK(f.update(fake(DpfLevel::Attention), t0 + 2499).level == DpfLevel::Ok);
        CHECK(f.update(fake(DpfLevel::Attention), t0 + 2500).level == DpfLevel::Attention);
        CHECK(f.update(fake(DpfLevel::Critical), t0 + 3000).level == DpfLevel::Attention);
        CHECK(f.update(fake(DpfLevel::Critical), t0 + 3999).level == DpfLevel::Attention);
        CHECK(f.update(fake(DpfLevel::Critical), t0 + 4000).level == DpfLevel::Critical);
        CHECK(f.update(fake(DpfLevel::Ok), t0 + 4500).level == DpfLevel::Critical);
        CHECK(f.update(fake(DpfLevel::Critical), t0 + 5000).level == DpfLevel::Critical); // short interruption
        CHECK(f.update(fake(DpfLevel::Ok), t0 + 5500).level == DpfLevel::Critical);
        CHECK(f.update(fake(DpfLevel::Ok), t0 + 7499).level == DpfLevel::Critical);
        CHECK(f.update(fake(DpfLevel::Ok), t0 + 7500).level == DpfLevel::Ok);
        f.reset();
        CHECK(f.update(fake(DpfLevel::Critical), t0 + 7600).level == DpfLevel::Critical);
    }
    DpfVerdictFilter f; // short peak, then back: not shown
    f.update(fake(DpfLevel::Ok), 0);
    f.update(fake(DpfLevel::Critical), 500);
    f.update(fake(DpfLevel::Ok), 1000);
    CHECK(f.update(fake(DpfLevel::Critical), 1500).level == DpfLevel::Ok);
    CHECK(f.update(fake(DpfLevel::Ok), 2000).level == DpfLevel::Ok);
    // alternating yellow and red: at least yellow after 2 s
    DpfVerdictFilter g; g.update(fake(DpfLevel::Ok), 0);
    DpfLevel shown = DpfLevel::Ok;
    for (uint32_t t = 500; t <= 2500; t += 500)
        shown = g.update(fake(t / 500 % 2 ? DpfLevel::Attention : DpfLevel::Critical), t).level;
    CHECK(shown == DpfLevel::Attention);
    // red -> a moment of orange -> green: the orange is no longer shown
    DpfVerdictFilter h; h.update(fake(DpfLevel::Critical), 0);
    h.update(fake(DpfLevel::RegenNeeded), 500);
    bool orangeShown = false;
    for (uint32_t t = 1000; t <= 2500; t += 500) orangeShown |= h.update(fake(DpfLevel::Ok), t).level == DpfLevel::RegenNeeded;
    CHECK(!orangeShown && h.update(fake(DpfLevel::Ok), 3000).level == DpfLevel::Ok);
    // yellow for 1 s, then steady orange: reaches orange
    DpfVerdictFilter k; k.update(fake(DpfLevel::Ok), 0);
    for (uint32_t t = 500; t <= 3500; t += 500) shown = k.update(fake(t <= 1000 ? DpfLevel::Attention : DpfLevel::RegenNeeded), t).level;
    CHECK(shown == DpfLevel::RegenNeeded);
    // green disappears immediately without the calculated soot; yellow waits 2 s
    DpfVerdictFilter m; m.update(fake(DpfLevel::Ok), 0);
    CHECK(m.update(fake(DpfLevel::Unknown), 500).level == DpfLevel::Unknown);
    DpfInput in = good(); in.at(DpfRow::SootCalculated) = miss(ObdState::Waiting); in.at(DpfRow::AshMass) = val(70);
    DpfVerdictFilter n; n.update(analyzeDpf(good()), 0);
    CHECK(n.update(analyzeDpf(in), 500).level == DpfLevel::Attention);
    DpfVerdictFilter q; q.update(fake(DpfLevel::Attention), 0);
    CHECK(q.update(fake(DpfLevel::Unknown), 500).level == DpfLevel::Attention);
}

// The last values, while the ECU is silent: the numbers, without any judgement.
// V13.9: an engine whose limits are not known. No colour and no verdict, whatever the values;
// the regeneration is still announced, because the ECU itself says it.
static void an_unknown_engine_gets_no_colours_and_no_verdict() {
    DpfInput in;
    for (uint8_t i = 0; i < DPF_ROW_COUNT; ++i) { in.rows[i].state = ObdState::Value; in.rows[i].value = 900; }
    in.at(DpfRow::AshMass).value = 83.5f; in.at(DpfRow::SootCalculated).value = 45; in.at(DpfRow::Offset).state = ObdState::NoIdentifier;
    in.rpm.state = ObdState::Value; in.rpm.value = 2000;
    CHECK(analyzeDpf(in).level == DpfLevel::Critical);     // with the limits of the 2.0 TDI
    in.limitsKnown = false; DpfAnalysis a = analyzeDpf(in);
    CHECK(a.level == DpfLevel::Unknown && !strcmp(a.headline, "No limits for this engine") && a.lines[0][0] != 0);
    for (uint8_t i = 0; i < DPF_ROW_COUNT; ++i) CHECK(a.rows[i] == (static_cast<DpfRow>(i) == DpfRow::Offset ? DpfLimit::Missing : DpfLimit::Neutral));
    CHECK(a.available == DPF_ROW_COUNT - 1 && a.total == DPF_ROW_COUNT - 1 && a.unconfirmed);
    in.ecuRegen = DpfRegenSignal::On; a = analyzeDpf(in);
    CHECK(a.level == DpfLevel::RegenActive && !strcmp(a.headline, "Regeneration running") && !strcmp(a.lines[1], "Announced by the ECU (01 8B)"));
    CHECK(a.row(DpfRow::AshMass) == DpfLimit::Neutral);
    in.rpm.value = 0; CHECK(analyzeDpf(in).level == DpfLevel::Unknown); // the engine is stopped: nothing burns
    // Hot sensors alone say nothing here: how hot this engine runs is not known.
    in.ecuRegen = DpfRegenSignal::Off; in.rpm.value = 2000; in.at(DpfRow::Egt3).value = 600; in.at(DpfRow::Egt4).value = 560;
    CHECK(analyzeDpf(in).level == DpfLevel::Unknown);
    // Before the first value there is nothing to say about limits: the same waiting text as on a known engine.
    DpfInput empty; const DpfAnalysis waiting = analyzeDpf(empty); empty.limitsKnown = false; const DpfAnalysis unknown = analyzeDpf(empty);
    CHECK(unknown.level == DpfLevel::Unknown && !strcmp(unknown.headline, waiting.headline) && !strcmp(unknown.lines[0], waiting.lines[0]));
    CHECK(strcmp(unknown.headline, "No limits for this engine") != 0);
}
static void old_values_have_no_verdict() {
    DpfInput in = good(); in.at(DpfRow::SootCalculated) = val(45); in.at(DpfRow::Egt4) = val(900); in.at(DpfRow::Pressure) = miss(ObdState::Waiting);
    in.ecuRegen = DpfRegenSignal::On;
    const DpfAnalysis a = withoutVerdict(in); CHECK(a.level == DpfLevel::Unknown); CHECK(a.headline[0] != 0); CHECK(a.available == a.total); CHECK(!a.unconfirmed);
    for (uint8_t i = 0; i < DPF_ROW_COUNT; ++i) CHECK(a.rows[i] == (in.rows[i].state == ObdState::Value ? DpfLimit::Neutral : DpfLimit::Missing));
}

int main() {
    good_is_green(); every_boundary(); soot_rules(); pressure_is_judged_at_its_own_rpm(); distance_never_alone(); lock_with_soot();
    regeneration_in_progress(); regeneration_told_by_the_ecu(); idle_pressure_limits_need_a_cool_filter(); insufficient_data(); pressure_needs_rpm(); two_reasons_in_order();
    display_rounding(); verdict_never_milder_than_rows(); filter_holds();
    old_values_have_no_verdict(); an_unknown_engine_gets_no_colours_and_no_verdict();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
