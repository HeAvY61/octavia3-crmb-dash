// PC tests: g++ -std=c++17 -Wall -Wextra tests/test_vehicle.cpp src/vehicle.cpp -o test_vehicle
// The VIN used here is invented: no car has it.
#include "../src/vehicle.h"
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static const char INVENTED_VIN[] = "TMBZZZNEZG0000000";
static VehicleSigns crmb() {
    VehicleSigns s; s.masksKnown = true;
    const uint8_t a[4] = {0xA0,0x01,0xB8,0x01}, b[4] = {0x02,0x80,0x03,0x01};
    memcpy(s.mask20, a, 4); memcpy(s.mask60, b, 4); return s;
}
static VehicleSigns cxxb() {
    VehicleSigns s; s.masksKnown = true; s.gearboxAnswers = true;
    const uint8_t a[4] = {0xB8,0x01,0xA0,0x01}, b[4] = {0x02,0x00,0x03,0x01};
    memcpy(s.mask20, a, 4); memcpy(s.mask60, b, 4); return s;
}
static std::string text(const Vehicle &v, bool ro = false) { char t[96]; describeVehicle(v, ro, t, sizeof(t)); return t; }
static std::string captureText(const Vehicle &v, const char *vin) { char t[181]; const size_t n = describeVehicleForCapture(v, vin, t, sizeof(t)); CHECK(n == strlen(t)); return t; }
static std::string logText(const Vehicle &v, const char *vin) { char t[192]; describeVehicleForLog(v, vin, t, sizeof(t)); return t; }

static void the_two_cars_are_told_apart_by_their_masks() {
    Vehicle v = recogniseVehicle(crmb());
    CHECK(v.engine == EngineId::Crmb && v.proof == EngineProof::Masks && v.gearbox == GearboxId::Manual && !strcmp(v.engineCode, "CRMB"));
    CHECK(engineSheet(v.engine).limitsKnown && !engineSheet(v.engine).oilInCluster);
    v = recogniseVehicle(cxxb());
    CHECK(v.engine == EngineId::Cxxb && v.proof == EngineProof::Masks && v.gearbox == GearboxId::Automatic);
    CHECK(!engineSheet(v.engine).limitsKnown && engineSheet(v.engine).oilInCluster);
    CHECK(text(v) == "1.6 TDI CXXB, DSG 7 (DQ200)");
}
static void an_unknown_car_gets_no_limits() {
    VehicleSigns s = crmb(); s.mask20[0] = 0xA8; // one PID more: another engine
    Vehicle v = recogniseVehicle(s);
    CHECK(v.engine == EngineId::Unknown && v.proof == EngineProof::None && v.engineCode[0] == '\0' && !engineSheet(v.engine).limitsKnown);
    CHECK(text(v) == "unknown engine" && text(v, true) == "motor necunoscut"); // no gearbox computer answers: that alone is not "manual"
    s.gearboxAnswers = true; CHECK(text(recogniseVehicle(s)) == "unknown engine, automatic" && text(recogniseVehicle(s), true) == "motor necunoscut, automata");
    // Nothing read yet: nothing is said, not even the gearbox.
    v = recogniseVehicle(VehicleSigns());
    CHECK(v.engine == EngineId::Unknown && v.gearbox == GearboxId::Unknown && text(v) == "unknown engine");
    CHECK(engineSheet(static_cast<EngineId>(99)).id == EngineId::Unknown);
}
static void the_code_said_by_the_ecu_is_stronger_than_the_masks() {
    VehicleSigns s = crmb(); strcpy(s.engineCode, "CRMB");
    CHECK(recogniseVehicle(s).proof == EngineProof::Both);
    // The masks of one engine with the code of another: the code wins.
    strcpy(s.engineCode, "CXXB");
    Vehicle v = recogniseVehicle(s); CHECK(v.engine == EngineId::Cxxb && v.proof == EngineProof::Code);
    // A code without a sheet is an engine we do not know, whatever the masks say.
    strcpy(s.engineCode, "DFGA");
    v = recogniseVehicle(s); CHECK(v.engine == EngineId::Unknown && !strcmp(v.engineCode, "DFGA") && text(v) == "engine DFGA, no sheet");
    // Before the masks: the code alone is enough.
    VehicleSigns early; strcpy(early.engineCode, "CRMB");
    v = recogniseVehicle(early); CHECK(v.engine == EngineId::Crmb && v.proof == EngineProof::Code && v.gearbox == GearboxId::Unknown);
    // Not four letters or digits: as if it was not said.
    for (const char *bad : {"CRM", "cr b", "\xFF\xFF\xFF\xFF", "    "}) {
        VehicleSigns b = crmb(); memcpy(b.engineCode, bad, strlen(bad) + 1);
        v = recogniseVehicle(b); CHECK(v.engine == EngineId::Crmb && v.proof == EngineProof::Masks);
    }
}
static void the_vin_names_only_make_model_and_year() {
    CHECK(vinLooksValid(INVENTED_VIN));
    VinInfo i = readVin(INVENTED_VIN);
    CHECK(!strcmp(i.make, "Skoda") && !strcmp(i.model, "Octavia 3") && i.year == 2016);
    VehicleSigns s = crmb(); strcpy(s.vin, INVENTED_VIN);
    CHECK(text(recogniseVehicle(s)) == "Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual");
    CHECK(readVin("TMBZZZNEZ90000000").year == 2009 && readVin("TMBZZZNEZA0000000").year == 2010 && readVin("TMBZZZNEZT0000000").year == 2026);
    CHECK(readVin("TMBZZZNEZZ0000000").year == 0 && readVin("TMBZZZNEZ00000000").year == 0);
    // A known maker with a model that is not in the list; a maker outside the group has no year rule.
    i = readVin("TMBZZZXXZG0000000"); CHECK(!strcmp(i.make, "Skoda") && i.model[0] == '\0' && i.year == 2016);
    i = readVin("VF1ZZZNEZG0000000"); CHECK(!strcmp(i.make, "Renault") && i.model[0] == '\0' && i.year == 0);
    i = readVin("XXXZZZNEZG0000000"); CHECK(i.make[0] == '\0' && i.year == 0);
    for (const char *bad : {"", "TMBZZZNEZG000000", "TMBZZZNEZG00000000", "TMBZZZNEZGO000000", "TMBZZZNEZG00000 0", "tmbzzznezg0000000"}) {
        CHECK(!vinLooksValid(bad)); CHECK(readVin(bad).make[0] == '\0');
    }
    CHECK(!vinLooksValid(nullptr));
}
static void the_log_line_has_the_vin_first_and_says_where_the_limits_come_from() {
    VehicleSigns s = crmb(); strcpy(s.vin, INVENTED_VIN); strcpy(s.engineCode, "CRMB");
    const Vehicle v = recogniseVehicle(s);
    CHECK(logText(v, INVENTED_VIN) == "VIN TMBZZZNEZG0000000; Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual (code and lists); limits from the guide");
    CHECK(logText(v, "") == "Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual (code and lists); limits from the guide"); // the owner does not want it written
    CHECK(logText(recogniseVehicle(cxxb()), "bad") == "1.6 TDI CXXB, DSG 7 (DQ200) (from the lists); unknown limits: the values stay white");
    CHECK(logText(recogniseVehicle(VehicleSigns()), nullptr) == "unknown engine; no limits: the values stay white");
    // The capture marker: key=value, only the characters of the capture format, at most 180.
    CHECK(captureText(v, INVENTED_VIN) == "vin=TMBZZZNEZG0000000;make=Skoda;model=Octavia_3;year=2016;engine=CRMB;engine_name=2.0_TDI;gearbox=manual;proof=code+lists;limits=1");
    CHECK(captureText(v, "") == "make=Skoda;model=Octavia_3;year=2016;engine=CRMB;engine_name=2.0_TDI;gearbox=manual;proof=code+lists;limits=1");
    CHECK(captureText(recogniseVehicle(cxxb()), nullptr) == "engine=CXXB;engine_name=1.6_TDI;gearbox=automatic;gearbox_name=DSG_7_DQ200;proof=lists;limits=0");
    CHECK(captureText(recogniseVehicle(VehicleSigns()), nullptr) == "gearbox=unknown;proof=none;limits=0");
    VehicleSigns other; strcpy(other.vin, "WDDZZZZZZAZ000000"); strcpy(other.engineCode, "DFGA"); other.masksKnown = true;
    const std::string strange = captureText(recogniseVehicle(other), other.vin);
    CHECK(strange == "vin=WDDZZZZZZAZ000000;make=Mercedes-Benz;engine=DFGA;gearbox=unknown;proof=none;limits=0");
    for (char ch : strange + captureText(v, INVENTED_VIN)) CHECK(isalnum(static_cast<unsigned char>(ch)) || strchr("_.:+-=;", ch) != nullptr);
    char cut[30]; CHECK(describeVehicleForCapture(v, INVENTED_VIN, cut, sizeof(cut)) < sizeof(cut));
    // Never past the end.
    char small[20]; const size_t n = describeVehicleForLog(v, INVENTED_VIN, small, sizeof(small)); CHECK(n == strlen(small) && n < sizeof(small));
    char tiny[1]; CHECK(describeVehicle(v, false, tiny, sizeof(tiny)) == 0 && describeVehicle(v, false, tiny, 0) == 0);
}
static void what_was_recognised_stays_while_the_ecu_is_silent() {
    VehicleMemory m; CHECK(!m.update(VehicleSigns())); CHECK(m.vehicle().engine == EngineId::Unknown);
    CHECK(m.update(cxxb())); CHECK(!m.update(cxxb()));
    // The ECU went silent: the masks are being read again and the gearbox flag is unchanged.
    VehicleSigns silent; CHECK(!m.update(silent)); CHECK(m.vehicle().engine == EngineId::Cxxb && m.vehicle().gearbox == GearboxId::Automatic);
    VehicleSigns later; strcpy(later.engineCode, "CXXB"); CHECK(m.update(later)); CHECK(m.vehicle().proof == EngineProof::Both);
    CHECK(m.vin()[0] == '\0'); VehicleSigns vin; strcpy(vin.vin, INVENTED_VIN); CHECK(m.update(vin)); CHECK(!strcmp(m.vehicle().vin.model, "Octavia 3") && !strcmp(m.vin(), INVENTED_VIN));
    VehicleSigns junk; strcpy(junk.vin, "short"); CHECK(!m.update(junk));
}

int main() {
    the_two_cars_are_told_apart_by_their_masks(); an_unknown_car_gets_no_limits(); the_code_said_by_the_ecu_is_stronger_than_the_masks();
    the_vin_names_only_make_model_and_year(); the_log_line_has_the_vin_first_and_says_where_the_limits_come_from();
    what_was_recognised_stays_while_the_ecu_is_silent();
    printf(failures ? "%d FAILED\n" : "all vehicle tests passed\n", failures);
    return failures != 0;
}
