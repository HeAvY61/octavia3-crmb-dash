// PC tests: g++ -std=c++17 -Wall -Wextra -pthread tests/test_log_format.cpp src/log_format.cpp src/obd_extra.cpp src/can_capture.cpp src/screen_shot.cpp -o test_log
// Once more with -DDASH_SD_LOG=0 for the variant without a card.
// The tests/ folder is not compiled by Arduino. sd_logger.cpp is included here
// for the task logic (LogWriter), which is given a simulated card.
#include "../src/sd_logger.cpp"
#include <algorithm>
#include <cmath>
#include <clocale>
#include <cstdio>
#include <cstring>
#include <limits>
#include <deque>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)
static void equal(const std::string &got, const std::string &want, int line) {
    ++checks;
    if (got != want) { ++failures; printf("FAIL line %d: [%s] expected [%s]\n", line, got.c_str(), want.c_str()); }
}
#define EQUAL(got, want) equal(got, want, __LINE__)

constexpr size_t SIGNALS = static_cast<size_t>(ObdSignal::OilTempUds); // V13: the later ones are at the end of the row
constexpr size_t FIRST_SIGNAL = 3; // after date, time, uptime_s
enum After : size_t { LEVEL = FIRST_SIGNAL + SIGNALS, REASON, MISSING, UNCONFIRMED, FRAMES, ERRORS, REQUESTS, RESPONSES, RATIO, GEAR, RAW_PRESSURE, RAW_OFFSET, FIRST_EXTRA,
    RAW_EGR = FIRST_EXTRA + FIRST_STUDY_VALUE, RAW_CHARGE_AIR, RAW_AFTERTREATMENT, RAW_LAMBDA, RAW_LAMBDA_SCALE, OIL_UDS, FIRST_STUDY,
    RAW_COOLANT_2 = FIRST_STUDY + EXTRA_VALUE_COUNT - FIRST_STUDY_VALUE, RAW_LAMBDA_2, AIR_AGE, LAMBDA_AGE, LOAD_AGE, PAGE, TRIP_METRES, TRIP_FUEL, TRIP_FUEL_METRES, FUEL_NOW, PICTURES, RAW_LAMBDA_24, GEARBOX, CLUSTER_OIL, GEAR_RAW, GEAR_SHOWN, CLUTCH_1, CLUTCH_2, COLUMNS_TOTAL };

static std::vector<std::string> split(const std::string &line) { // only rows without quotes
    std::vector<std::string> cells(1);
    for (char c : line) {
        if (c == ';') cells.emplace_back();
        else if (c != '\n') cells.back() += c;
    }
    return cells;
}
static std::string rowText(const LogRow &row) {
    char out[LOG_LINE_SIZE];
    const size_t length = formatLogRow(row, out, sizeof(out));
    CHECK(length > 0 && length == strlen(out) && out[length - 1] == '\n');
    return out;
}
static std::string headerText() {
    char out[LOG_LINE_SIZE];
    const size_t length = formatLogHeader(out, sizeof(out));
    CHECK(length > 0 && length == strlen(out));
    return out;
}
static std::string eventText(const char *type, const char *text) {
    char out[LOG_LINE_SIZE];
    LogTime time;
    time.uptimeMs = 1500;
    formatLogEvent(time, type, text, out, sizeof(out));
    return out;
}
static LogTime clockTime(uint32_t uptimeMs = 12345, uint8_t second = 2) {
    LogTime t;
    t.uptimeMs = uptimeMs; t.rtcValid = true;
    t.year = 2026; t.month = 12; t.day = 15; t.hour = 8; t.minute = 5; t.second = second;
    return t;
}
static ObdReading value(float v, bool standard = true) {
    ObdReading r; r.value = v; r.state = ObdState::Value; r.standard = standard; return r;
}
static ObdReading &at(LogRow &row, ObdSignal s) { return row.readings[static_cast<size_t>(s)]; }
static std::string cellOf(ObdSignal s, float v) {
    LogRow row; at(row, s) = value(v);
    return split(rowText(row))[FIRST_SIGNAL + static_cast<size_t>(s)];
}

static void testHeader() {
    EQUAL(headerText(),
        "data;ora;uptime_s;turatie_rpm;viteza_kmh;sarcina_motor_pct;lichid_racire_C;presiune_admisie_kPa;"
        "aer_admisie_C;presiune_ambientala_kPa;tensiune_ecu_V;ulei_motor_C;erori_motor_nr;cuplu_pct;"
        "cuplu_referinta_Nm;funingine_calculata_g_neconfirmat;funingine_masurata_g_neconfirmat;cenusa_volum_l;"
        "cenusa_masa_g_neconfirmat;presiune_dpf_hPa;offset_presiune_dpf_hPa;distanta_regenerare_km_neconfirmat;"
        "blocare_regenerare_cod_neconfirmat;egt1_C;egt3_C;egt4_C;nivel_dpf;motiv_dpf;parametri_lipsa;"
        "surse_neconfirmate;cadre_can;erori_can;cereri_obd;raspunsuri_obd;rpm_pe_kmh;treapta;"
        "presiune_dpf_14F5_brut_neconfirmat;offset_dpf_14F5_brut_neconfirmat;"
        "debit_aer_g_s;presiune_rampa_bar;aer_exterior_C;pedala_pct;egr_cerut_pct;egr_masurat_pct;aer_racit_1_C;aer_racit_2_C;"
        "ecu_regenerare_activa;ecu_regenerare_tip;ecu_regenerare_prag_pct;ecu_regenerare_interval_min;ecu_regenerare_interval_km;"
        "raspuns_01_69_hex;raspuns_01_77_hex;raspuns_01_8B_hex;raspuns_01_34_hex;raspuns_01_4F_hex;ulei_motor_22_11BE_C_neconfirmat;"
        "clapeta_ceruta_pct;clapeta_pct;timp_de_la_pornire_s;km_de_la_stergere_erori;incalziri_de_la_stergere_erori;km_cu_martor_aprins;"
        "lichid_racire_2_C;raspuns_01_67_hex;raspuns_01_35_hex;"
        "vechime_aer_s;vechime_lambda_s;vechime_sarcina_s;pagina_nr;trip_distanta_m;trip_motorina_g;trip_metri_cu_motorina;"
        "consum_acum_g_s;imagini_pe_s;raspuns_01_24_hex;cutie"
        ";ulei_bord_714_202F_C_neconfirmat;cutie_7E1_3816_brut_neconfirmat;treapta_afisata;ambreiaj1_7E1_102B_brut_neconfirmat;ambreiaj2_7E1_102C_brut_neconfirmat\n");
    const auto cells = split(headerText());
    CHECK(cells.size() == COLUMNS_TOTAL);
    CHECK(std::set<std::string>(cells.begin(), cells.end()).size() == cells.size());
}

// V12.8: decoded values and, for the answers not yet checked on the car, all their bytes.
static void testExtras() {
    LogRow row;
    auto cells = split(rowText(row));
    for (size_t i = FIRST_EXTRA; i < AIR_AGE; ++i) EQUAL(cells[i], "");
    const auto set = [&](ObdExtra e, std::vector<uint8_t> bytes) {
        ObdExtraData &d = row.extras[static_cast<size_t>(e)]; d.length = static_cast<uint8_t>(bytes.size()); std::copy(bytes.begin(), bytes.end(), d.data);
    };
    set(ObdExtra::AirFlow, {0x04,0xD2}); set(ObdExtra::RailPressure, {0x0B,0xB8}); set(ObdExtra::AmbientTemp, {0x1E}); set(ObdExtra::Pedal, {0x80});
    set(ObdExtra::Egr, {0x01,0x80}); set(ObdExtra::ChargeAir, {0x01,0x46,0,0,0}); set(ObdExtra::Aftertreatment, {0x73,0x01,0x80,0x01,0x68,0x01,0x2C});
    set(ObdExtra::Lambda, {0x80,0x00,0x7F,0xFF}); set(ObdExtra::LambdaScale, {0x02,0,0,0});
    cells = split(rowText(row));
    const char *want[] = {"12,34", "300,0", "-10", "50,2", "", "", "30", "", "1", "0", "50,2", "360", "300",
                          "01 80", "01 46 00 00 00", "73 01 80 01 68 01 2C", "80 00 7F FF", "02 00 00 00"};
    for (size_t i = FIRST_EXTRA; i < OIL_UDS; ++i) EQUAL(cells[i], want[i - FIRST_EXTRA]);
    CHECK(sizeof(want) / sizeof(want[0]) == OIL_UDS - FIRST_EXTRA);
    for (size_t i = FIRST_STUDY; i < AIR_AGE; ++i) EQUAL(cells[i], "");
    // V13.3: the study values, after all the old columns.
    set(ObdExtra::ThrottleAsked, {0x80}); set(ObdExtra::Throttle, {0x33}); set(ObdExtra::RunTime, {0x01,0x2C}); set(ObdExtra::ClearedKm, {0x12,0x34});
    set(ObdExtra::ClearedWarmUps, {0xFF}); set(ObdExtra::WarningKm, {0,0}); set(ObdExtra::Coolant2, {0x03,0x7A,0x50}); set(ObdExtra::Lambda2, {0x80,0,0x7F,0xFF}); set(ObdExtra::LambdaVoltage, {0x0A,0,0x7F,0xFF});
    cells = split(rowText(row));
    const char *study[] = {"50,2", "20,0", "300", "4660", "255", "0", "40", "03 7A 50", "80 00 7F FF"};
    for (size_t i = FIRST_STUDY; i < AIR_AGE; ++i) EQUAL(cells[i], study[i - FIRST_STUDY]);
    CHECK(sizeof(study) / sizeof(study[0]) == AIR_AGE - FIRST_STUDY); EQUAL(cells[OIL_UDS], "");
    EQUAL(cells[RAW_LAMBDA_24], "0A 00 7F FF"); EQUAL(cells[GEARBOX], "manuala"); row.automatic = true; EQUAL(split(rowText(row))[GEARBOX], "automata");
    // V13.9: what the cluster and the gearbox said. Empty where nothing was read.
    for (size_t i = CLUSTER_OIL; i <= CLUTCH_2; ++i) EQUAL(cells[i], "");
    row.hasClusterOil = true; row.clusterOilC = 86; row.gearRaw = 5; row.gearShown = 3; row.clutch1Raw = 0; row.clutch2Raw = 255;
    cells = split(rowText(row)); EQUAL(cells[CLUSTER_OIL], "86"); EQUAL(cells[GEAR_RAW], "5"); EQUAL(cells[GEAR_SHOWN], "3"); EQUAL(cells[CLUTCH_1], "0"); EQUAL(cells[CLUTCH_2], "255");
    row.gearShown = LogRow::GEAR_REVERSE; EQUAL(split(rowText(row))[GEAR_SHOWN], "R"); row.gearShown = 0; EQUAL(split(rowText(row))[GEAR_SHOWN], "");
}

// V13.5: what the board already knows, without any request: how old the values of the consumption
// are, what it has counted and what it was showing.
static void testOwnValues() {
    LogRow row;
    auto cells = split(rowText(row));
    for (size_t i : {AIR_AGE, LAMBDA_AGE, LOAD_AGE, FUEL_NOW}) EQUAL(cells[i], ""); // never read
    EQUAL(cells[PAGE], "0"); EQUAL(cells[TRIP_METRES], "0"); EQUAL(cells[TRIP_FUEL], "0,0"); EQUAL(cells[PICTURES], "0,0");
    row.airAgeMs = 0; row.lambdaAgeMs = 1249; row.loadAgeMs = 15000; row.page = 17; row.tripM = 24400; row.tripFuelG = 1042.25f; row.tripFuelM = 24012.5f;
    row.hasFuelNow = true; row.fuelNowGs = 0; row.pictures = 18.5f;
    cells = split(rowText(row));
    const char *want[] = {"0,0", "1,2", "15,0", "17", "24400", "1042,3", "24013", "0,000", "18,5"};
    for (size_t i = AIR_AGE; i < RAW_LAMBDA_24; ++i) EQUAL(cells[i], want[i - AIR_AGE]);
    row.fuelNowGs = 0.6184f; EQUAL(split(rowText(row))[FUEL_NOW], "0,618");
    row.fuelNowGs = NAN; row.tripFuelG = INFINITY; cells = split(rowText(row)); EQUAL(cells[FUEL_NOW], ""); EQUAL(cells[TRIP_FUEL], "");
}

// V13: the oil read with 22 11BE. A signal like the others, but its column is the last one.
static void testOilColumn() {
    LogRow row; at(row, ObdSignal::OilTempUds) = value(86.84f, false);
    auto cells = split(rowText(row));
    CHECK(cells.size() == COLUMNS_TOTAL); EQUAL(cells[OIL_UDS], "86,8"); EQUAL(cells[UNCONFIRMED], "");
    for (size_t i = FIRST_SIGNAL; i < LEVEL; ++i) EQUAL(cells[i], "");
    at(row, ObdSignal::OilTempUds).state = ObdState::Unsupported; cells = split(rowText(row));
    EQUAL(cells[OIL_UDS], ""); EQUAL(cells[MISSING], "refuzat:ulei_motor_22_11BE_C");
}

// Each signal ends up in its own column and nowhere else.
static void testEveryColumn() {
    const char *want[SIGNALS] = {
        "7,25", "7", "7,3", "7", "7", "7", "7", "7,250", "7", "7", "7", "7",
        "7,25", "7,25", "7,250", "7,25", "7,3", "7,3", "7,250", "7", "7,3", "7,3", "7,3"
    };
    for (size_t i = 0; i < SIGNALS; ++i) {
        LogRow row;
        row.readings[i] = value(7.25f);
        const auto cells = split(rowText(row));
        CHECK(cells.size() == COLUMNS_TOTAL);
        for (size_t j = 0; j < SIGNALS; ++j) EQUAL(cells[FIRST_SIGNAL + j], i == j ? want[i] : "");
        EQUAL(cells[MISSING], "");
        EQUAL(cells[UNCONFIRMED], "");
    }
    LogRow row;
    row.time = clockTime();
    row.canFrames = 4294967295u; row.canErrors = 2; row.requests = 3; row.responses = 4;
    const char *levels[] = {"OK", "Date insuficiente", "Atentie", "Regenerare necesara", "Regenerare probabila", "Critic", ""};
    for (uint8_t level = 0; level < 7; ++level) {
        row.dpfLevel = level;
        const auto cells = split(rowText(row));
        EQUAL(cells[LEVEL], levels[level]);
        EQUAL(cells[0], "2026-12-15"); EQUAL(cells[1], "08:05:02"); EQUAL(cells[2], "12,3");
        EQUAL(cells[FRAMES], "4294967295"); EQUAL(cells[ERRORS], "2");
        EQUAL(cells[REQUESTS], "3"); EQUAL(cells[RESPONSES], "4");
        EQUAL(cells[RATIO], ""); EQUAL(cells[GEAR], "");
    }
    row.rpmPerKmh = 25.587f; row.gear = 4;
    { LogRow r = row; EQUAL(split(rowText(r))[RAW_PRESSURE], ""); EQUAL(split(rowText(r))[RAW_OFFSET], "");
      r.rawPressure = 42; r.rawOffset = 5; EQUAL(split(rowText(r))[RAW_PRESSURE], "");
      r.hasRawPressure = r.hasRawOffset = true; EQUAL(split(rowText(r))[RAW_PRESSURE], "42"); EQUAL(split(rowText(r))[RAW_OFFSET], "5");
      r.rawPressure = -32768; r.rawOffset = 0; EQUAL(split(rowText(r))[RAW_PRESSURE], "-32768"); EQUAL(split(rowText(r))[RAW_OFFSET], "0"); }
    EQUAL(split(rowText(row))[RATIO], "25,59"); EQUAL(split(rowText(row))[GEAR], "4");
    for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1.0f, 1e9f}) {
        row.rpmPerKmh = bad; row.gear = 0;
        EQUAL(split(rowText(row))[RATIO], ""); EQUAL(split(rowText(row))[GEAR], "");
    }
}

static void testTime() {
    LogRow row;
    EQUAL(rowText(row).substr(0, 6), ";;0,0;");
    row.time.uptimeMs = 4294967295u;
    EQUAL(rowText(row).substr(0, 12), ";;4294967,2;");
    row.time = clockTime(); row.time.rtcValid = false;
    EQUAL(rowText(row).substr(0, 7), ";;12,3;");
    row.time = clockTime(); row.time.month = 13; // RTC that returns nonsense
    EQUAL(rowText(row).substr(0, 7), ";;12,3;");
}

static void testNumbers() {
    EQUAL(cellOf(ObdSignal::SootMeasured, -5.0f), "-5,00");
    EQUAL(cellOf(ObdSignal::SootMeasured, -0.01f), "-0,01");
    EQUAL(cellOf(ObdSignal::SootMeasured, -0.004f), "0,00"); // not "-0,00"
    EQUAL(cellOf(ObdSignal::SootMeasured, 12.34f), "12,34");
    EQUAL(cellOf(ObdSignal::SootMeasured, 9.996f), "10,00");
    EQUAL(cellOf(ObdSignal::Egt1, 930.04f), "930,0");
    EQUAL(cellOf(ObdSignal::Egt1, -273.1f), "-273,1");
    EQUAL(cellOf(ObdSignal::CoolantTemp, -40), "-40");
    EQUAL(cellOf(ObdSignal::Rpm, 770.5f), "770,50");
    EQUAL(cellOf(ObdSignal::EcuVoltage, 14.052f), "14,052");
    EQUAL(cellOf(ObdSignal::Speed, 0), "0"); // a measured zero stays zero
    EQUAL(cellOf(ObdSignal::Speed, -0.0f), "0");
    EQUAL(cellOf(ObdSignal::DpfDistance, 999999936.0f), "999999936,000");
}

static void testMissing() {
    LogRow row;
    at(row, ObdSignal::SootMeasured).state = ObdState::NeedsSession;
    EQUAL(split(rowText(row))[MISSING], "cere_sesiune:funingine_masurata_g");
    at(row, ObdSignal::SootCalculated).state = ObdState::NeedsSession;
    at(row, ObdSignal::AshVolume).state = ObdState::NoIdentifier;
    at(row, ObdSignal::OilTemp).state = ObdState::Unsupported;
    at(row, ObdSignal::Egt4).state = ObdState::NoReply;
    // An old value left in the structure must not appear.
    at(row, ObdSignal::OilTemp).value = 88;
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    const float wrong[] = {nan, inf, -inf, 1e9f, -3.4e38f};
    for (float v : wrong) {
        at(row, ObdSignal::Egt3) = value(v, false);
        const auto cells = split(rowText(row));
        CHECK(cells.size() == COLUMNS_TOTAL);
        for (size_t i = 0; i < SIGNALS; ++i) EQUAL(cells[FIRST_SIGNAL + i], "");
        EQUAL(cells[MISSING], "fara_identificator:cenusa_volum_l refuzat:ulei_motor_C "
                              "cere_sesiune:funingine_calculata_g,funingine_masurata_g fara_raspuns:egt4_C "
                              "valoare_invalida:egt3_C");
        EQUAL(cells[UNCONFIRMED], "");
    }
}

static void testUnconfirmed() {
    LogRow row;
    for (auto &reading : row.readings) reading = value(1, true);
    EQUAL(split(rowText(row))[UNCONFIRMED], "");
    at(row, ObdSignal::SootCalculated).standard = false; // already marked in the header
    at(row, ObdSignal::Egt3).standard = false;
    EQUAL(split(rowText(row))[UNCONFIRMED], "egt3_C");
    at(row, ObdSignal::Egt4).standard = false;
    EQUAL(split(rowText(row))[UNCONFIRMED], "egt3_C,egt4_C");
}

static void testText() {
    EQUAL(eventText("VCDS", "22 114F -> 62 114F 04 D2"), ";;1,5;VCDS;22 114F -> 62 114F 04 D2\n");
    EQUAL(eventText("OBD", "a;b \"c\""), ";;1,5;OBD;\"a;b \"\"c\"\"\"\n");
    EQUAL(eventText("OBD", "unu\r\ndoi\ntrei\tpatru\rcinci"), ";;1,5;OBD;unu doi trei patru cinci\n");
    EQUAL(eventText("OBD", "a\x01\x1b\x7f" "b\xC8\x99"), ";;1,5;OBD;ab??\n");
    EQUAL(eventText("OBD", "=1+1"), ";;1,5;OBD; =1+1\n");
    EQUAL(eventText("OBD", "-;"), ";;1,5;OBD;\" -;\"\n");
    EQUAL(eventText(nullptr, nullptr), ";;1,5;;\n");
    EQUAL(eventText("a;b", ""), ";;1,5;\"a;b\";\n");
    LogRow row;
    strcpy(row.dpfReason, "EGT 1 peste 800 C; opreste");
    CHECK(rowText(row).find(";\"EGT 1 peste 800 C; opreste\";") != std::string::npos);
    memset(row.dpfReason, 'x', sizeof(row.dpfReason)); // without a terminating zero
    EQUAL(split(rowText(row))[REASON], std::string(sizeof(row.dpfReason) - 1, 'x'));
}

// At any smaller size: 0, empty text and nothing written past the buffer.
template <typename Format> static void limits(Format format) {
    char full[LOG_LINE_SIZE];
    const size_t length = format(full, sizeof(full));
    CHECK(length > 0 && full[length] == '\0');
    for (size_t size = 0; size <= length + 2; ++size) {
        std::string guard(LOG_LINE_SIZE + 8, '#');
        const size_t got = format(&guard[0], size);
        ++checks;
        bool good = got == (size > length ? length : 0);
        if (size > 0) good = good && strlen(guard.c_str()) == got;
        for (size_t i = size; i < guard.size(); ++i) good = good && guard[i] == '#';
        if (!good) { ++failures; printf("FAIL buffer of %u bytes\n", static_cast<unsigned>(size)); }
    }
    CHECK(format(nullptr, 100) == 0);
}
static LogRow widestRow() {
    LogRow row;
    row.time = clockTime(4294967295u);
    for (size_t i = 0; i < SIGNALS; ++i) {
        row.readings[i] = value(-999999936.0f, false);
    }
    memset(row.dpfReason, '"', sizeof(row.dpfReason));
    row.dpfLevel = static_cast<uint8_t>(DpfLevel::RegenActive);
    row.canFrames = row.canErrors = row.requests = row.responses = 4294967295u;
    row.rpmPerKmh = 999999; row.gear = 255; row.automatic = true;
    row.airAgeMs = row.lambdaAgeMs = row.loadAgeMs = 4294967294u; row.page = 255; row.tripM = 4294967295u; row.tripFuelG = row.tripFuelM = 999999936.0f;
    row.hasFuelNow = true; row.fuelNowGs = row.pictures = 999999936.0f;
    row.hasRawPressure = row.hasRawOffset = true; row.rawPressure = row.rawOffset = -32768;
    for (size_t i = 0; i < OBD_EXTRA_COUNT; ++i) { // the longest text: raw bytes or decoded values
        row.extras[i].length = i == static_cast<size_t>(ObdExtra::Egr) || i == static_cast<size_t>(ObdExtra::ChargeAir) ||
                               i == static_cast<size_t>(ObdExtra::Lambda) || i == static_cast<size_t>(ObdExtra::LambdaScale) ||
                               i == static_cast<size_t>(ObdExtra::LambdaVoltage) || i == static_cast<size_t>(ObdExtra::Coolant2) || i == static_cast<size_t>(ObdExtra::Lambda2) ? 18 :
                               i == static_cast<size_t>(ObdExtra::RunTime) || i == static_cast<size_t>(ObdExtra::ClearedKm) || i == static_cast<size_t>(ObdExtra::WarningKm) ? 2 :
                               i == static_cast<size_t>(ObdExtra::Aftertreatment) ? 7 : i < 2 ? 2 : 1;
        memset(row.extras[i].data, 0xFF, sizeof(row.extras[i].data));
    }
    return row;
}
static void testLimits() {
    limits([](char *out, size_t size) { return formatLogHeader(out, size); });
    limits([](char *out, size_t size) { return formatLogEventHeader(out, size); });
    const LogRow wide = widestRow();
    limits([&](char *out, size_t size) { return formatLogRow(wide, out, size); });
    limits([](char *out, size_t size) { return formatLogEvent(clockTime(), "OBD", "a;\"b\"", out, size); });
    limits([](char *out, size_t size) { return formatLogFileName(clockTime(), 0, true, out, size); });

    // LOG_LINE_SIZE is enough for any mix: the longest value plus the
    // longest reason for every signal, even if they cannot occur together.
    LogRow missing = wide;
    for (auto &reading : missing.readings) reading.state = ObdState::NoIdentifier;
    // The raw bytes may also be 18 for 8B, and 69 and 77 may be decoded too.
    const size_t both = rowText(wide).size() + rowText(missing).size() - 2 * 18 * 3 + 5 * 20 + 11 * 3 + 4 * 6 + 4; // 01 34 and 01 4F once; 67 decoded too
    printf("header %u, longest row %u, row without values %u, upper bound %u bytes\n",
           static_cast<unsigned>(headerText().size()), static_cast<unsigned>(rowText(wide).size()),
           static_cast<unsigned>(rowText(missing).size()), static_cast<unsigned>(both));
    CHECK(both < LOG_LINE_SIZE);
    char out[LOG_LINE_SIZE];
    const std::string type(LOG_EVENT_TYPE - 1, '"'), text(LOG_EVENT_TEXT - 1, '"');
    CHECK(formatLogEvent(clockTime(4294967295u), type.c_str(), text.c_str(), out, sizeof(out)) > 0);
}

static std::string fileName(const LogTime &time, uint32_t number, bool events) {
    char out[LOG_NAME_SIZE];
    CHECK(formatLogFileName(time, number, events, out, sizeof(out)) == strlen(out));
    return out;
}
static void testFileNames() {
    EQUAL(fileName(clockTime(), 12, false), "/LOG/20261215_080502.csv");
    EQUAL(fileName(clockTime(), 12, true), "/LOG/20261215_080502_EV.csv");
    EQUAL(fileName(LogTime(), 12, false), "/LOG/LOG00012.csv");
    EQUAL(fileName(LogTime(), 12, true), "/LOG/LOG00012_EV.csv");
    EQUAL(fileName(LogTime(), 4294967295u, true), "/LOG/LOG4294967295_EV.csv");
    uint32_t n = 77;
    CHECK(parseLogFileNumber("LOG00012.csv", n) && n == 12);
    CHECK(parseLogFileNumber("log00013_ev.CSV", n) && n == 13);
    CHECK(parseLogFileNumber("LOG123456.csv", n) && n == 123456);
    n = 77;
    const char *others[] = {"", "L", "LOG", "LOG.csv", "LOG00012", "LOG00012.txt", "LOG00012.csv.bak", "LOG12.csv",
                            "LOG00012_E.csv", "LOG999999999.csv", "20261215_080502.csv", "DLOG00012.csv"};
    for (const char *other : others) CHECK(!parseLogFileNumber(other, n) && n == 77);
    CHECK(!parseLogFileNumber(nullptr, n));
}

static void testParseFileName() {
    LogFileInfo info;
    CHECK(parseLogFileName("20261215_080502.csv", info));
    CHECK(info.dated && !info.events && info.time.year == 2026 && info.time.month == 12 && info.time.day == 15);
    CHECK(info.time.hour == 8 && info.time.minute == 5 && info.time.second == 2);
    CHECK(parseLogFileName("20261215_080502_ev.CSV", info) && info.dated && info.events);
    CHECK(parseLogFileName("LOG00012.csv", info) && !info.dated && !info.events && info.number == 12);
    CHECK(parseLogFileName("log123456_EV.csv", info) && !info.dated && info.events && info.number == 123456);
    CHECK(parseLogFileName("20280229_000000.csv", info));
    const char *others[] = {"", "notes.txt", "20261215_080502", "20261215_080502.csv.bak", "20261215_080502_EV.txt",
                            "x20261215_080502.csv", "20261215-080502.csv", "2026125_080502.csv", "20261315_080502.csv",
                            "20270229_000000.csv", "20260431_000000.csv", "20261200_080502.csv", "20261215_240000.csv",
                            "19991215_080502.csv", "21001215_080502.csv", "20261215_080502_EV_EV.csv",
                            "LOG000012.csv", "LOG00000.csv", "LOG0012.csv", "LOG00012.txt", "202612150_080502.csv"};
    for (const char *other : others) CHECK(!parseLogFileName(other, info));
    CHECK(!parseLogFileName(nullptr, info));
}

static LogTime at_(uint16_t y, uint8_t mo, uint8_t d, uint8_t h = 0, uint8_t mi = 0, uint8_t s = 0) {
    LogTime t;
    t.rtcValid = true; t.year = y; t.month = mo; t.day = d; t.hour = h; t.minute = mi; t.second = s;
    return t;
}
static void testCalendar() {
    CHECK(logTimeSeconds(at_(2000, 1, 1)) == 0);
    CHECK(logTimeSeconds(at_(2000, 1, 2, 1, 1, 1)) == 86400 + 3661);
    CHECK(logTimeSeconds(at_(2001, 1, 1)) == 366LL * 86400);
    // Each day follows the one before it, across months and leap years.
    const uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int64_t expected = 0;
    bool good = true;
    for (uint16_t y = 2000; y <= 2099; ++y) {
        for (uint8_t m = 1; m <= 12; ++m) {
            const uint8_t last = static_cast<uint8_t>(days[m - 1] + (m == 2 && y % 4 == 0 ? 1 : 0));
            for (uint8_t d = 1; d <= last; ++d, expected += 86400) {
                good = good && logTimeIsReal(at_(y, m, d)) && logTimeSeconds(at_(y, m, d)) == expected;
            }
            good = good && !logTimeIsReal(at_(y, m, static_cast<uint8_t>(last + 1)));
        }
    }
    CHECK(good);
    LogTime t = at_(2026, 1, 1);
    t.rtcValid = false;
    CHECK(!logTimeIsReal(t));

    LogTime built;
    CHECK(parseBuildDate("Dec 14 2026", built) && built.year == 2026 && built.month == 12 && built.day == 14);
    CHECK(parseBuildDate("Jan  4 2027", built) && built.year == 2027 && built.month == 1 && built.day == 4);
    CHECK(logTimeIsReal(built) && built.hour == 0);
    CHECK(!parseBuildDate("Foo 14 2026", built) && !parseBuildDate("", built) && !parseBuildDate(nullptr, built));
    CHECK(parseBuildDate(__DATE__, built));
}

static void testLocale() {
    const std::string before = rowText(widestRow());
    const char *used = nullptr;
    for (const char *name : {"de-DE", "German_Germany.1252", "de_DE.UTF-8", "ro-RO"}) {
        if (used == nullptr) used = setlocale(LC_ALL, name);
    }
    char probe[8];
    snprintf(probe, sizeof(probe), "%.1f", 1.5);
    printf("locale %s, printf writes %s\n", used == nullptr ? "unavailable" : used, probe);
    EQUAL(rowText(widestRow()), before);
    setlocale(LC_ALL, "C");
}

#if DASH_SD_LOG
// ---------------------------------------------------------------- LogWriter

#include "fakes/fake_card.h"

struct FakeRaw final : RawSource { // records are short strings; "I" starts an INFO
    std::deque<std::string> records; bool on = false; uint32_t dropped = 0, made = 0;
    bool wanted() override { return on; }
    bool empty() override { return records.empty(); }
    bool atInfo() override { return !records.empty() && records.front()[0] == 'I'; }
    size_t next(char *out) override {
        if (records.empty()) return 0;
        const std::string r = records.front(); records.pop_front(); memcpy(out, r.data(), r.size()); return r.size();
    }
    void discard() override { dropped += static_cast<uint32_t>(records.size()); records.clear(); }
    void lost(uint32_t n) override { dropped += n; }
    void add(bool info = false) { char b[16]; snprintf(b, sizeof(b), "%c%u\n", info ? 'I' : 'F', ++made); records.push_back(b); }
};

struct Bench {
    static constexpr size_t CAPACITY = 16 * 1024;
    FakeCard card;
    std::vector<char> rows = std::vector<char>(CAPACITY), events = std::vector<char>(CAPACITY);
    LogWriter writer;
    uint32_t now = 0xFFFFF000u; // millis() passes through 0 during the tests
    bool rtc = true;
    uint32_t sent = 0;
    std::vector<char> blocks = std::vector<char>(LogReader::MEMORY_BYTES);
    std::vector<CopiedList::Entry> copied = std::vector<CopiedList::Entry>(CopiedList::ENTRIES);
    Bench() {
        card.allCopied = true; // the rules about age; those about copying are in tests/test_log_reader.cpp
        writer.begin(card, rows.data(), events.data(), CAPACITY);
        writer.setReader(blocks.data(), copied.data());
        writer.setBuildDate("Dec  1 2026"); // otherwise the tests would depend on the build day
    }
    void clock(const LogTime &t, bool trusted = true) { writer.setClock(t, trusted, now); }
    void old(const std::string &base) { card.files["/LOG/" + base + ".csv"] = "v\n"; card.files["/LOG/" + base + "_EV.csv"] = "v\n"; }
    bool has(const std::string &file) const { return card.files.count("/LOG/" + file) != 0; }
    bool both(const std::string &base) const { return has(base + ".csv") && has(base + "_EV.csv"); }
    bool neither(const std::string &base) const { return !has(base + ".csv") && !has(base + "_EV.csv"); }
    LogTime time() const { // a clock that runs along with "now"
        const uint32_t s = (now - 0xFFFFF000u) / 1000;
        LogTime t = clockTime(now, static_cast<uint8_t>(s % 60));
        t.minute = static_cast<uint8_t>(s / 60 % 60); t.hour = static_cast<uint8_t>(s / 3600 % 24);
        t.rtcValid = rtc;
        return t;
    }
    void row() { LogRow r; r.time = time(); r.requests = ++sent; writer.addRow(r, now); }
    void event(const char *text) { writer.addEvent(time(), "VCDS", text, now); }
    // Time passes; one row every rowMs (0 = no rows).
    void run(uint32_t ms, uint32_t rowMs = 0) {
        for (uint32_t t = 0; t < ms; t += 250) {
            now += 250;
            if (rowMs != 0 && t % rowMs == 0) row();
            writer.poll(now);
        }
    }
    SdLogStatus status() const { return writer.status; }
    std::string name() const { return writer.name.load(); }
};
static size_t countLines(const std::string &text, const char *part) {
    size_t n = 0;
    for (size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) ++n;
    return n;
}
// Rows 1..sent each appear exactly once, in order, except for the lost ones.
static void everyRowOnce(const Bench &b, uint32_t allowedLost, int line) {
    std::multiset<uint32_t> seen;
    const std::string text = b.card.all("");
    for (size_t at = 0; at < text.size();) {
        const size_t end = text.find('\n', at);
        const auto cells = split(text.substr(at, end - at));
        ++checks;
        if (cells.size() != COLUMNS_TOTAL) { ++failures; printf("FAIL line %d: broken row\n", line); }
        else if (cells[0] != "data") seen.insert(static_cast<uint32_t>(std::stoul(cells[REQUESTS])));
        at = end + 1;
    }
    uint32_t lost = 0, twice = 0;
    for (uint32_t i = 1; i <= b.sent; ++i) { if (seen.count(i) == 0) ++lost; if (seen.count(i) > 1) ++twice; }
    ++checks;
    if (lost != allowedLost || twice != 0) {
        ++failures;
        printf("FAIL line %d: %u rows missing (expected %u), %u duplicated\n", line, lost, allowedLost, twice);
    }
}

// Like everyRowOnce, without the old files added by the test (content "v").
static void everyRowOnceExcept(Bench &b, int line) {
    for (auto it = b.card.files.begin(); it != b.card.files.end();) {
        if (it->second == "v\n") it = b.card.files.erase(it);
        else ++it;
    }
    everyRowOnce(b, b.writer.dropped, line);
}

static void testNormalRun() {
    Bench b;
    CHECK(b.status() == SdLogStatus::NoCard);
    b.run(1000);
    CHECK(b.status() == SdLogStatus::Ready && b.name() == "-" && b.card.files.empty());
    b.event("inainte de primul rand");
    b.run(20000);
    CHECK(b.card.files.empty()); // the events wait for the first row
    b.row();
    b.run(5500);
    CHECK(b.status() == SdLogStatus::Writing && b.card.files.size() == 2);
    const std::string rows = b.name(), events = rows.substr(0, rows.size() - 4) + "_EV.csv";
    CHECK(b.card.files.count(rows) == 1 && b.card.files.count(events) == 1);
    CHECK(b.card.files[rows].rfind(headerText(), 0) == 0);
    CHECK(b.card.files[events].rfind("data;ora;uptime_s;tip;text\n", 0) == 0);
    CHECK(b.card.files[events].find("inainte de primul rand") != std::string::npos);
    b.run(600000, 500);
    b.run(6000);
    CHECK(b.card.files.size() == 2 && b.card.freeCalls == 1 && b.card.mounts == 1);
    CHECK(b.writer.written == b.sent + 1 && b.writer.dropped == 0);
    CHECK(b.writer.freeMb == b.card.free / (1024 * 1024));
    everyRowOnce(b, 0, __LINE__);
    CHECK(!b.card.misuse);
}

static void testFlushTiming() {
    Bench b;
    b.run(500);
    b.row();
    b.run(4750);
    CHECK(b.card.files.empty());
    b.run(500);
    CHECK(b.card.files.size() == 1); // every 5 s
    const size_t before = b.card.files.begin()->second.size();
    while (b.card.files.begin()->second.size() == before && b.sent < 1000) { b.row(); b.writer.poll(b.now); }
    const size_t block = b.card.files.begin()->second.size() - before;
    CHECK(block >= 4096 && block < 4096 + LOG_LINE_SIZE); // every 4 KB, without time passing
}

// The ECU never replies, but VCDS is being listened to.
static void testEventsOnly() {
    Bench b;
    b.run(1000);
    b.event("22 2609 -> 62 2609 04 D2");
    b.run(59000);
    CHECK(b.card.files.empty());
    b.run(2000);
    CHECK(b.card.files.size() == 1 && b.name().find("_EV.csv") != std::string::npos);
    CHECK(b.status() == SdLogStatus::Writing);
    b.event("al doilea");
    b.run(5500); // the file is open: 5 s
    CHECK(b.card.all("EV").find("al doilea") != std::string::npos);
    const std::string events = b.name();
    b.row();
    b.run(5500);
    CHECK(b.card.files.size() == 2 && b.name() + "x" == events.substr(0, events.size() - 7) + ".csvx");

    Bench full; // many events: does not wait 60 s
    full.run(1000);
    for (int i = 0; i < 80; ++i) full.event("22 2609 -> 62 2609 04 D2, un text obisnuit");
    full.run(500);
    CHECK(full.card.files.size() == 1 && countLines(full.card.all("EV"), "obisnuit") == 80);
}

static void testLateCard() {
    Bench b;
    b.card.present = false;
    b.event("devreme");
    b.run(95000, 2000);
    CHECK(b.status() == SdLogStatus::NoCard && b.card.mounts == 4); // 0, 30, 60, 90 s
    CHECK(b.name() == "-" && b.writer.freeMb == 0);
    b.card.present = true;
    b.run(40000, 2000);
    CHECK(b.status() == SdLogStatus::Writing);
    b.run(6000);
    CHECK(b.card.all("EV").find("devreme") != std::string::npos);
    everyRowOnce(b, b.writer.dropped, __LINE__);
}

// No card for a long time: the oldest lines are lost, all of them counted.
static void testBufferOverflow() {
    Bench b;
    b.card.present = false;
    b.run(1800000, 1000);
    const uint32_t dropped = b.writer.dropped;
    CHECK(dropped > 0 && dropped < b.sent);
    b.card.present = true;
    b.run(40000);
    CHECK(b.writer.dropped == dropped && b.writer.written == b.sent - dropped);
    everyRowOnce(b, dropped, __LINE__);
    CHECK(b.card.all("").find(";" + std::to_string(b.sent) + ";0;;;;" + std::string(AIR_AGE - FIRST_EXTRA, ';') + ";;;;0;0;0,0;0;;0,0;;manuala;;;;;\n") != std::string::npos); // the last one stayed
    LineBuffer tiny;
    char data[16];
    tiny.begin(data, sizeof(data));
    CHECK(tiny.add("o linie prea lunga\n", 19, 0) == 1 && tiny.lines() == 0);
    CHECK(tiny.add("abcdefg\n", 8, 0) == 0 && tiny.add("hijklmn\n", 8, 0) == 0);
    CHECK(tiny.add("o\n", 2, 0) == 1 && tiny.lines() == 2 && std::string(data, tiny.size()) == "hijklmn\no\n");
    CHECK(tiny.add("0123456789abcde\n", 16, 0) == 2 && tiny.lines() == 1 && tiny.size() == 16);
}

static void testRemovedWhileWriting() {
    Bench b;
    b.run(20000, 500);
    const std::string first = b.name();
    b.card.present = false;
    b.run(5500, 500);
    CHECK(b.status() == SdLogStatus::Error && b.name() == "-" && b.writer.freeMb == 0);
    b.run(5500, 500);
    CHECK(b.status() == SdLogStatus::NoCard); // it was tried again after 5 s
    b.card.present = true;
    b.run(36000, 500);
    CHECK(b.status() == SdLogStatus::Writing && b.name() != first && b.name() != "-");
    CHECK(b.card.lastSlow);
    b.run(6000);
    everyRowOnce(b, 0, __LINE__);
    CHECK(b.writer.dropped == 0 && !b.card.misuse);

    Bench idle; // removed while nothing is being written
    idle.run(1000);
    CHECK(idle.status() == SdLogStatus::Ready);
    idle.card.present = false;
    idle.run(10500);
    CHECK(idle.status() == SdLogStatus::NoCard);
}

static void testWriteErrors() {
    Bench b;
    b.run(10000, 500);
    b.card.failAfter = 0; // a single error
    b.run(5500, 500);
    CHECK(b.status() == SdLogStatus::Error);
    b.card.failAfter = SIZE_MAX;
    b.run(11000, 500);
    CHECK(b.status() == SdLogStatus::Writing && b.card.files.size() == 2);
    b.run(6000);
    everyRowOnce(b, 0, __LINE__);

    Bench bad; // card that mounts but does not write: it does not fill up with files
    bad.card.failAppend = true;
    bad.run(600000, 1000);
    CHECK(bad.card.files.size() <= 22 && bad.writer.written == 0);
    Bench header; // error after the header
    header.run(1000);
    header.card.failAfter = 1;
    header.run(6000, 1000);
    CHECK(header.status() == SdLogStatus::Error && header.writer.written == 0);
    header.card.failAfter = SIZE_MAX;
    header.run(15000, 1000);
    header.run(6000);
    everyRowOnce(header, 0, __LINE__);
    Bench readOnly;
    readOnly.card.failCreate = true;
    readOnly.run(20000, 1000);
    CHECK(readOnly.status() == SdLogStatus::Error && !readOnly.card.misuse);
}

static void testFull() {
    Bench b;
    b.card.free = 19ULL * 1024 * 1024;
    b.run(1000, 250);
    CHECK(b.status() == SdLogStatus::Full && b.writer.freeMb == 19 && b.card.files.empty());
    b.card.free = 8ULL * 1024 * 1024 * 1024; // another card
    b.run(36000, 1000);
    CHECK(b.status() == SdLogStatus::Writing);

    Bench filling;
    filling.card.free = 20ULL * 1024 * 1024 + 30000;
    filling.run(300000, 250);
    CHECK(filling.status() == SdLogStatus::Full && filling.name() == "-");
    CHECK(filling.card.free > 20ULL * 1024 * 1024 - 2 * Bench::CAPACITY && filling.writer.written > 0);
    CHECK(!filling.card.misuse);
}

static void testRotation() {
    Bench b;
    b.run(1000);
    b.event("inceput");
    uint32_t rows = 0;
    while (b.card.files.size() < 3 && rows < 1000000) { b.row(); ++rows; b.now += 50; b.writer.poll(b.now); }
    b.event("dupa");
    b.run(6000, 1000);
    CHECK(b.card.files.size() == 4);
    size_t biggest = 0;
    for (const auto &file : b.card.files) if (file.second.size() > biggest) biggest = file.second.size();
    CHECK(biggest >= 50u * 1024 * 1024 && biggest < 50u * 1024 * 1024 + Bench::CAPACITY);
    const std::string last = b.name();
    CHECK(b.card.files[last.substr(0, last.size() - 4) + "_EV.csv"].find("dupa") != std::string::npos);
    b.run(6000);
    everyRowOnce(b, 0, __LINE__);
    CHECK(b.card.mounts == 1 && !b.card.misuse);
}

// V13.9: who the car is stands at the start of every events file, also of one begun later.
static void testFirstEvent() {
    Bench b;
    b.run(1000);
    const auto eventsFile = [&b]() { const std::string n = b.name(); return b.card.files[n.substr(0, n.size() - 4) + "_EV.csv"]; };
    const auto secondLine = [](const std::string &text) { const size_t a = text.find('\n') + 1; return text.substr(a, text.find('\n', a) - a); };
    b.event("inainte");
    b.writer.setFirstEvent(b.time(), "MASINA", "VIN TMBZZZNEZG0000000; Skoda Octavia 3", b.now);
    b.run(20000, 500);
    const std::string first = b.name();
    CHECK(countLines(eventsFile(), ";MASINA;\"VIN TMBZZZNEZG0000000; Skoda Octavia 3\"\n") == 1); // told once, where it came
    // The card was taken out and put back: a new file, and the car is its first event.
    b.card.present = false; b.run(11000, 500);
    b.card.present = true; b.run(36000, 500);
    CHECK(b.name() != first && b.name() != "-");
    CHECK(secondLine(eventsFile()).find(";MASINA;\"VIN TMBZZZNEZG0000000; Skoda Octavia 3\"") != std::string::npos);
    CHECK(countLines(eventsFile(), ";MASINA;") == 1);
    // It also has an events file when nothing else happens in that drive.
    const std::string second = b.name();
    while (b.name() == second) { b.row(); b.now += 50; b.writer.poll(b.now); }
    b.run(6000, 1000);
    CHECK(secondLine(eventsFile()).find(";MASINA;\"VIN TMBZZZNEZG0000000") != std::string::npos && countLines(eventsFile(), ";MASINA;") == 1);
    // Another car, or more is known: written where it came, and from then on only the new text.
    b.writer.setFirstEvent(b.time(), "MASINA", "1.6 TDI CXXB", b.now);
    b.run(6000, 1000);
    CHECK(countLines(eventsFile(), ";MASINA;1.6 TDI CXXB\n") == 1 && countLines(eventsFile(), ";MASINA;") == 2);
    b.card.present = false; b.run(11000, 500);
    b.card.present = true; b.run(36000, 500);
    CHECK(secondLine(eventsFile()).find(";MASINA;1.6 TDI CXXB") != std::string::npos && countLines(eventsFile(), ";MASINA;") == 1);
    CHECK(!b.card.misuse);
    // Nothing is said about the car: files as before.
    Bench plain; plain.run(20000, 500);
    CHECK(plain.card.files.size() == 1 && plain.card.all("").find("MASINA") == std::string::npos);
}

static void testNumbering() {
    Bench b;
    b.rtc = false;
    b.card.files["/LOG/LOG00041_EV.csv"] = "vechi\n";
    b.card.files["/LOG/LOG00007.csv"] = "vechi\n";
    b.card.files["/LOG/20250101_000000.csv"] = "vechi\n";
    b.row();
    b.run(6000);
    EQUAL(b.name(), "/LOG/LOG00042.csv");
    Bench stuck; // RTC that always shows the same time
    stuck.card.files["/LOG/20261215_080502_EV.csv"] = "vechi\n";
    LogRow row;
    row.time = clockTime();
    stuck.writer.addRow(row, stuck.now);
    stuck.run(6000);
    EQUAL(stuck.name(), "/LOG/LOG00001.csv");
    EQUAL(stuck.card.files["/LOG/20261215_080502_EV.csv"], "vechi\n");
}

static void testNameStaysReadable() {
    Bench b;
    b.run(6000, 500);
    const char *shown = b.writer.name; // read by the interface just before the change
    const std::string copy = shown;
    for (int i = 0; i < 7; ++i) {
        b.card.failAfter = 0;
        b.run(6000, 500);
        b.card.failAfter = SIZE_MAX;
        b.run(40000, 500);
    }
    CHECK(b.name() != copy && b.card.files.size() == 8);
    EQUAL(shown, copy);
}
// ---------------------------------------------------------------- cleanup

// 10 recent sessions, so that the old ones are no longer protected by the minimum of 10.
static void recent(Bench &b, const char *day) {
    for (int i = 0; i < 10; ++i) b.old(std::string(day) + "_00000" + std::to_string(i));
}

static void testSevenDays() {
    struct Case { LogTime now; const char *day, *kept, *gone; };
    const Case cases[] = {
        {at_(2026, 12, 15, 8, 5, 2), "20261214", "20261208_080502", "20261208_080501"},
        {at_(2027, 1, 5, 12), "20270104", "20261229_120000", "20261229_115959"}, // Dec -> Jan
        {at_(2028, 3, 1), "20280229", "20280223_000000", "20280222_235959"},     // leap year
        {at_(2027, 3, 1), "20270228", "20270222_000000", "20270221_235959"},     // ordinary year
        {at_(2029, 1, 1), "20281231", "20281225_000000", "20281224_235959"},     // after a leap year
    };
    for (const Case &c : cases) {
        Bench b;
        recent(b, c.day);
        b.old(c.kept); b.old(c.gone); b.old("20260101_000000");
        b.clock(c.now);
        b.run(10000);
        CHECK(b.both(c.kept));
        CHECK(b.neither(c.gone));
        CHECK(b.neither("20260101_000000"));
        CHECK(!b.card.misuse && !b.card.listing);
    }
}

static void testUntrustedClock() {
    const LogTime good = at_(2027, 1, 20);
    LogTime noRtc = good;
    noRtc.rtcValid = false;
    const LogTime wrong[] = {noRtc, at_(2027, 2, 30), at_(2027, 13, 1), at_(2026, 11, 30, 23, 59, 59), at_(2000, 1, 1),
                             LogTime()};
    Bench b;
    recent(b, "20261001");
    b.old("20260101_000000");
    for (int i = 1; i <= 25; ++i) b.old("LOG000" + std::to_string(10 + i));
    const size_t count = b.card.files.size();
    b.run(5000); // without setClock
    CHECK(b.card.files.size() == count && b.card.lists == 0);
    b.clock(good, false);
    b.run(5000);
    CHECK(b.card.files.size() == count && b.card.lists == 0);
    for (const LogTime &t : wrong) {
        b.clock(t);
        b.run(5000);
        CHECK(b.card.files.size() == count && b.card.lists == 0);
    }
    b.clock(at_(2026, 12, 1)); // the build day itself is accepted
    b.run(10000);
    CHECK(b.neither("20260101_000000") && b.neither("LOG00011") && !b.has("LOG00015.csv"));

    // Default: the build date of this file.
    FakeCard card;
    std::vector<char> rows(1024), events(1024);
    LogWriter writer;
    std::vector<CopiedList::Entry> copied(CopiedList::ENTRIES);
    std::vector<char> blocks(LogReader::MEMORY_BYTES);
    card.allCopied = true;
    writer.begin(card, rows.data(), events.data(), 1024);
    writer.setReader(blocks.data(), copied.data());
    for (int i = 1; i <= 25; ++i) card.files["/LOG/LOG000" + std::to_string(10 + i) + ".csv"] = "v\n";
    writer.setClock(at_(2001, 1, 1), true, 0);
    for (uint32_t t = 0; t < 10000; t += 250) writer.poll(t);
    CHECK(card.files.size() == 25);
    writer.setClock(at_(2099, 1, 1), true, 10000);
    for (uint32_t t = 10000; t < 20000; t += 250) writer.poll(t);
    CHECK(card.files.size() == 20);
}

static void testKeepNewest() {
    Bench b; // all old: the last 10 dated and the last 20 undated ones stay
    for (int i = 10; i < 22; ++i) b.old("202601" + std::to_string(i) + "_120000");
    for (int i = 1; i <= 25; ++i) b.old("LOG000" + std::to_string(10 + i));
    b.clock(at_(2026, 12, 15));
    b.run(20000);
    CHECK(b.neither("20260110_120000") && b.neither("20260111_120000"));
    for (int i = 12; i < 22; ++i) CHECK(b.both("202601" + std::to_string(i) + "_120000"));
    for (int i = 11; i <= 15; ++i) CHECK(b.neither("LOG000" + std::to_string(i)));
    for (int i = 16; i <= 35; ++i) CHECK(b.both("LOG000" + std::to_string(i)));
    CHECK(countLines(b.card.all("EV"), "v\n") == 30);
    b.run(70000);
    CHECK(countLines(b.card.all("EV"), ";SD;") == 1);
    CHECK(b.card.all("EV").find("2026-12-15;00:00:00;") != std::string::npos);
    CHECK(b.card.all("EV").find("14 fisiere") != std::string::npos);
    CHECK(!b.card.misuse);
}

// Startups without the ECU leave only "_EV": they must not push the drives out of the 10.
static void testEventsOnlySessions() {
    Bench b;
    for (int i = 10; i < 22; ++i) b.old("202601" + std::to_string(i) + "_120000");
    for (int i = 10; i < 22; ++i) b.card.files["/LOG/202602" + std::to_string(i) + "_120000_EV.csv"] = "v\n";
    b.card.files["/LOG/20251231_120000_EV.csv"] = "v\n";
    b.clock(at_(2026, 12, 15));
    b.run(20000);
    CHECK(b.neither("20260110_120000") && b.neither("20260111_120000"));
    for (int i = 12; i < 22; ++i) CHECK(b.both("202601" + std::to_string(i) + "_120000"));
    // Older than the tenth session with rows: deleted; newer: they stay.
    CHECK(!b.has("20251231_120000_EV.csv"));
    for (int i = 10; i < 22; ++i) CHECK(b.has("202602" + std::to_string(i) + "_120000_EV.csv"));
    CHECK(b.card.removes == 5 && !b.card.misuse);

    Bench few; // fewer than 10 sessions with rows: all stay
    for (int i = 10; i < 13; ++i) few.old("202601" + std::to_string(i) + "_120000");
    for (int i = 10; i < 30; ++i) few.card.files["/LOG/202602" + std::to_string(i) + "_120000_EV.csv"] = "v\n";
    few.clock(at_(2026, 12, 15));
    few.run(20000);
    for (int i = 10; i < 13; ++i) CHECK(few.both("202601" + std::to_string(i) + "_120000"));
    CHECK(few.card.removes == 0 && !few.card.misuse);
}

static void testFutureAndForeign() {
    Bench b;
    for (int i = 10; i < 20; ++i) b.old("202701" + std::to_string(i) + "_120000"); // future
    for (int i = 10; i < 20; ++i) b.old("202601" + std::to_string(i) + "_120000");
    const size_t count = b.card.files.size();
    b.clock(at_(2026, 12, 15));
    b.run(20000);
    CHECK(b.card.files.size() == count && b.card.removes == 0); // future ones do not take the places of the 10

    Bench f;
    recent(f, "20261214");
    const char *foreign[] = {"/LOG/notes.txt", "/LOG/20200101_000000.csv.bak", "/LOG/LOG000012.csv",
                             "/LOG/20200230_000000.csv", "/LOG/20200101_000000_EV.txt", "/LOG/x20200101_000000.csv",
                             "/LOG/un nume foarte lung pe care jurnalul nu il scrie niciodata 20200101_000000.csv"};
    for (const char *path : foreign) f.card.files[path] = "al meu\n";
    f.card.files["/LOG/20200101_000000_ev.CSV"] = "v\n"; // FAT: letter case does not matter
    f.clock(at_(2026, 12, 15));
    f.run(20000);
    for (const char *path : foreign) CHECK(f.card.files.count(path) == 1);
    CHECK(!f.has("20200101_000000_ev.CSV") && f.card.removes == 1);
}

static void testLoneFiles() {
    Bench b;
    recent(b, "20261214");
    b.card.files["/LOG/20260101_000000.csv"] = "v\n";
    b.card.files["/LOG/20260102_000000_EV.csv"] = "v\n";
    for (int i = 21; i <= 40; ++i) b.old("LOG000" + std::to_string(i));
    b.card.files["/LOG/LOG00001.csv"] = "v\n";
    b.card.files["/LOG/LOG00002_EV.csv"] = "v\n";
    b.clock(at_(2026, 12, 15));
    b.run(20000);
    CHECK(b.neither("20260101_000000") && b.neither("20260102_000000"));
    CHECK(b.neither("LOG00001") && b.neither("LOG00002") && b.both("LOG00021"));
    CHECK(b.card.removes == 4);
}

static void testCurrentSession() {
    Bench b; // started with the wrong clock, then corrected: still not deleted
    b.row(); // 2026-12-15 08:05
    b.run(6000);
    b.event("x");
    b.run(6000);
    const std::string current = b.name();
    recent(b, "20270301");
    b.old("20260101_000000");
    b.clock(at_(2027, 3, 5));
    b.run(20000);
    CHECK(b.neither("20260101_000000"));
    CHECK(b.card.files.count(current) == 1 && b.card.files.count(current.substr(0, current.size() - 4) + "_EV.csv") == 1);
    CHECK(!b.card.misuse);

    Bench next; // the row waits: the name of the next session is protected
    next.run(500);
    recent(next, "20270301");
    next.card.files["/LOG/20261215_080500_EV.csv"] = "v\n";
    LogRow row;
    row.time = at_(2026, 12, 15, 8, 5, 0);
    next.writer.addRow(row, next.now);
    next.clock(at_(2027, 3, 5));
    next.run(3000);
    CHECK(next.card.lists > 0 && next.has("20261215_080500_EV.csv"));

    Bench undated; // no RTC at startup, the clock comes later
    undated.rtc = false;
    undated.row();
    undated.run(6000);
    EQUAL(undated.name(), "/LOG/LOG00001.csv");
    for (int i = 2; i <= 30; ++i) undated.old("LOG000" + std::to_string(10 + i));
    undated.clock(at_(2026, 12, 15));
    undated.run(20000);
    CHECK(undated.has("LOG00001.csv") && undated.neither("LOG00012") && !undated.card.misuse);
}

static void testFullCard() {
    for (int clockFirst = 0; clockFirst < 2; ++clockFirst) {
        Bench b;
        recent(b, "20261214");
        for (int i = 10; i < 20; ++i) b.old("202601" + std::to_string(i) + "_120000");
        b.card.free = 5ULL * 1024 * 1024;
        b.card.freedPerRemove = 2ULL * 1024 * 1024;
        if (clockFirst == 0) {
            b.run(2000, 250);
            CHECK(b.status() == SdLogStatus::Full && b.card.removes == 0 && !b.card.mounted);
        }
        b.clock(at_(2026, 12, 15));
        b.run(8000, 500); // without waiting for the 30 s
        CHECK(b.card.removes == 20 && b.card.freeCalls == (clockFirst == 0 ? 3 : 2));
        CHECK(b.status() == SdLogStatus::Writing && b.writer.freeMb >= 44);
        b.run(6000);
        everyRowOnceExcept(b, __LINE__);
        CHECK(b.card.all("EV").find(";SD;") != std::string::npos && !b.card.misuse);
    }

    Bench nothing; // full and nothing to delete: as before
    nothing.card.free = 5ULL * 1024 * 1024;
    nothing.clock(at_(2026, 12, 15));
    nothing.run(5000, 500);
    CHECK(nothing.status() == SdLogStatus::Full && !nothing.card.mounted && nothing.card.mounts == 1);
    nothing.run(60000, 500);
    CHECK(nothing.status() == SdLogStatus::Full && nothing.card.mounts == 3);
    CHECK(nothing.card.files.empty() && !nothing.card.misuse);

    Bench still; // it is deleted, but still not enough
    recent(still, "20261214");
    still.old("20260101_000000");
    still.card.free = 5ULL * 1024 * 1024;
    still.clock(at_(2026, 12, 15));
    still.run(5000, 500);
    CHECK(still.neither("20260101_000000") && still.status() == SdLogStatus::Full && !still.card.mounted);
    CHECK(!still.card.misuse);
}

static void testRemoveFails() {
    Bench b;
    recent(b, "20261214");
    b.old("20260101_000000"); b.old("20260102_000000");
    b.card.failRemove = {"/LOG/20260101_000000.csv"};
    b.clock(at_(2026, 12, 15));
    b.run(70000);
    CHECK(b.has("20260101_000000.csv") && !b.has("20260101_000000_EV.csv") && b.neither("20260102_000000"));
    CHECK(b.card.removes == 4 && b.status() != SdLogStatus::Error && b.card.mounts == 1);
    CHECK(b.card.all("EV").find("3 fisiere") != std::string::npos);

    Bench none; // nothing deleted: no line, no new file
    recent(none, "20261214");
    none.old("20260101_000000");
    none.card.failRemove = {"/LOG/20260101_000000.csv", "/LOG/20260101_000000_EV.csv"};
    const size_t count = none.card.files.size();
    none.clock(at_(2026, 12, 15));
    none.run(70000);
    CHECK(none.card.files.size() == count && none.card.removes == 2);
}

static void testCleanupPacing() {
    Bench b;
    for (int i = 100; i < 300; ++i) b.old("LOG00" + std::to_string(i));
    b.clock(at_(2026, 12, 15));
    int listed = 0, removed = 0, mostListed = 0, mostRemoved = 0;
    for (int i = 0; i < 1000; ++i) {
        b.now += 250;
        if (i % 2 == 0) b.row();
        b.writer.poll(b.now);
        mostListed = std::max(mostListed, b.card.listed - listed);
        mostRemoved = std::max(mostRemoved, b.card.removes - removed);
        listed = b.card.listed; removed = b.card.removes;
    }
    CHECK(mostListed <= 16 && mostRemoved <= 2 && b.card.removes == 360);
    CHECK(!b.card.listing && !b.card.misuse && b.card.lists == 2);
    b.run(6000);
    everyRowOnceExcept(b, __LINE__);

    // Only once per mount.
    recent(b, "20261214");
    b.old("20260101_000000");
    b.clock(at_(2026, 12, 16));
    b.run(20000);
    CHECK(b.both("20260101_000000") && b.card.lists == 2);
    b.card.failAfter = 0;
    b.run(6000, 500);
    b.card.failAfter = SIZE_MAX;
    b.run(20000, 500);
    CHECK(b.neither("20260101_000000") && b.card.lists == 4 && !b.card.misuse);
}

static void testCleanupInterrupted() {
    const auto fill = [](Bench &b) { for (int i = 100; i < 160; ++i) b.old("LOG00" + std::to_string(i)); };
    Bench b; // the clock becomes untrusted in the middle of the cleanup
    fill(b);
    b.clock(at_(2026, 12, 15));
    while (b.card.removes == 0) b.run(250);
    b.clock(at_(2026, 12, 15), false);
    const int removed = b.card.removes;
    b.run(20000);
    CHECK(b.card.removes == removed && !b.card.listing);
    b.clock(at_(2026, 12, 15));
    b.run(70000);
    CHECK(b.card.files.size() == 40 + 1 && !b.card.misuse); // 20 sessions and the present events

    Bench pulled; // card removed during the cleanup
    fill(pulled);
    pulled.clock(at_(2026, 12, 15));
    pulled.run(1000);
    pulled.card.present = false;
    pulled.run(20000);
    CHECK(pulled.status() == SdLogStatus::NoCard && !pulled.card.listing && !pulled.card.misuse);
    pulled.card.present = true;
    pulled.run(90000);
    CHECK(pulled.neither("LOG00100") && pulled.both("LOG00159") && !pulled.card.misuse);

    Bench broken; // the folder cannot be read
    fill(broken);
    broken.card.failList = true;
    broken.clock(at_(2026, 12, 15));
    broken.run(8000, 500);
    CHECK(broken.card.removes == 0 && broken.status() == SdLogStatus::Writing && !broken.card.misuse);
}
// ---- Raw capture file
struct RawBench : Bench {
    FakeRaw raw; std::vector<char> chunk = std::vector<char>(LogWriter::RAW_CHUNK_BYTES);
    RawBench() { writer.setRaw(raw, chunk.data(), 0x3FA2910C); }
    void feed(uint32_t ms, uint32_t perPoll) { for (uint32_t t = 0; t < ms; t += 250) { for (uint32_t i = 0; i < perPoll; ++i) raw.add(raw.made % 100 == 0); run(250); } }
    std::vector<std::string> captures() const { std::vector<std::string> n; for (const auto &f : card.files) if (f.first.find("/CAN_") != std::string::npos) n.push_back(f.first); return n; }
    uint32_t inOrder() const { // how many records are on the card; 0 when repeated or out of order
        uint32_t n = 0, last = 0;
        for (const auto &name : captures()) { const std::string &all = card.files.at(name); std::istringstream in(all.substr(0, all.rfind('\n') + 1)); std::string line; while (std::getline(in, line)) { const uint32_t v = static_cast<uint32_t>(std::stoul(line.substr(1))); if (v <= last) return 0; last = v; ++n; } }
        return n;
    }
};
static LogTime december(uint8_t second) { LogTime t; t.rtcValid = true; t.year = 2026; t.month = 12; t.day = 15; t.hour = 10; t.minute = 20; t.second = second; return t; }
static void testRawFile() {
    RawBench b; b.clock(december(30)); b.run(5000, 1000); CHECK(b.captures().empty() && b.writer.rawStatus == SdCaptureStatus::Off);
    b.raw.on = true; b.run(500); CHECK(b.writer.rawStatus == SdCaptureStatus::Waiting && b.captures().empty());
    for (int i = 0; i < 40; ++i) { b.row(); b.feed(1000, 300); CHECK(b.card.unsynced < 4u * 300 * 8); }
    CHECK(b.writer.rawStatus == SdCaptureStatus::Writing && b.has("CAN_20261215_102030.log") && std::string(b.writer.rawName.load()) == "/LOG/CAN_20261215_102030.log");
    b.raw.add(); b.raw.on = false; b.run(250); // what was recorded before "off" is still written
    CHECK(b.inOrder() == b.raw.made && b.raw.dropped == 0 && b.card.unsynced == 0);
    CHECK(b.writer.rawStatus == SdCaptureStatus::Off && b.card.open[RAW].empty());
    CHECK(countLines(b.card.files["/LOG/CAN_20261215_102030.log"], "\n") == b.raw.made);
    b.run(6000); CHECK(b.writer.written == 1 + b.sent - 1 && b.writer.dropped == 0 && !b.card.misuse); // the normal log is not touched
    b.raw.on = true; b.feed(1000, 5); CHECK(b.captures().size() == 2 && b.has("CAN_3FA2910C_02.log")); // same second: another name
}
static void testRawRotation() {
    RawBench b; b.clock(december(1)); b.raw.on = true; b.raw.made = 99; // the first record is INFO
    const std::string body(200, 'x'); uint32_t n = 0; size_t infoFirst = 0;
    b.card.free = 4ULL << 30;
    while (b.captures().size() < 3 && n < 4000000) { for (int i = 0; i < 280; ++i, ++n) b.raw.records.push_back((n % 1000 == 0 ? "I" : "F") + body + "\n"); if (n % 28000 == 0) b.clock(december(static_cast<uint8_t>(n / 28000 % 60))); b.run(250); b.card.files["/LOG/x"].clear(); }
    b.run(1250); // the first part of the last file
    for (const auto &f : b.captures()) infoFirst += b.card.files[f][0] == 'I';
    CHECK(b.captures().size() == 3 && infoFirst == 3 && b.raw.dropped == 0 && !b.card.misuse);
    for (const auto &f : b.captures()) CHECK(b.card.files[f].size() <= LogWriter::RAW_MAX_FILE_BYTES + 300000);
}
static void testRawProblems() {
    { RawBench b; b.card.present = false; b.raw.on = true; b.feed(20000, 10); CHECK(b.writer.rawStatus == SdCaptureStatus::Waiting); // no card
      b.card.present = true; b.feed(40000, 10); CHECK(b.writer.rawStatus == SdCaptureStatus::Writing); b.raw.on = false; b.run(500); CHECK(b.inOrder() == b.raw.made); }
    { RawBench b; b.card.present = false; b.raw.on = true; b.feed(3000, 10); b.raw.on = false; b.run(500); CHECK(b.raw.empty() && b.raw.dropped == 120); }
    { RawBench b; b.raw.on = true; b.feed(5000, 10); b.card.failAfter = 0; b.feed(1000, 10); CHECK(b.status() == SdLogStatus::Error); // write error, then a new file
      b.card.failAfter = SIZE_MAX; b.feed(40000, 10); b.raw.on = false; b.run(500); CHECK(b.captures().size() == 2 && b.inOrder() > 0 && b.raw.dropped > 0 && b.inOrder() + b.raw.dropped <= b.raw.made && !b.card.misuse); }
    { RawBench b; b.card.free = LogWriter::RAW_MIN_FREE_BYTES + 2000; b.raw.on = true; b.feed(30000, 20); // little space: the normal log goes on
      CHECK(b.writer.rawStatus == SdCaptureStatus::Full && b.raw.dropped > 0 && b.raw.empty() && b.captures().size() == 1);
      b.run(20000, 1000); CHECK(b.status() == SdLogStatus::Writing && b.writer.written > 10); b.raw.on = false; b.run(500); CHECK(b.writer.rawStatus == SdCaptureStatus::Off); }
}
static void testRawBlocks() { // a fast bus: whole blocks, at most one other write a second, nothing lost
    RawBench b; b.clock(december(1)); b.raw.on = true; b.raw.made = 99; const std::string body(50, 'x'); uint32_t n = 100; size_t pieces = 0;
    for (int i = 0; i < 400; ++i) { // 100 ms with 400 records of 56 bytes
        for (int k = 0; k < 400; ++k, ++n) { char t[16]; snprintf(t, sizeof(t), "%c%06u", n % 1000 == 0 || n == 100 ? 'I' : 'F', n); b.raw.records.push_back(t + body + "\n"); }
        do { b.now += 10; b.writer.poll(b.now); ++pieces; } while (b.writer.hurry() && pieces < 100000); b.now += 80;
    }
    CHECK(b.card.splitBlocks == 0 && b.card.rawWrites < 400 * 400 * 58 / 32768 + 3 * 45); b.raw.on = false; b.run(500);
    CHECK(b.inOrder() == 400 * 400 && b.raw.dropped == 0 && !b.card.misuse);
    // The card fails while a part is still in memory: every record is on the card or counted.
    for (size_t fail = 0; fail < 9; ++fail) { RawBench e; e.clock(december(1)); e.raw.on = true; e.feed(1000, 10); e.card.failAfter = fail; e.feed(5000, 1300);
        e.raw.on = false; e.run(750); const uint32_t whole = e.inOrder(); CHECK(e.status() == SdLogStatus::Error && (whole > 0 || fail == 0) && e.raw.dropped > 0 && whole + e.raw.dropped == e.raw.made); e.run(60000); CHECK(e.raw.empty() && !e.card.misuse); }
}
// ---- Pictures of the screen
static void testShot() {
    char p[SHOT_NAME_SIZE];
    CHECK(formatShotFileName("Ascultare", december(30), 1, 0, p, sizeof(p)) && !strcmp(p, "/SHOT/Ascultare_20261215_102030.bmp"));
    CHECK(formatShotFileName("DPF", december(30), 1, 2, p, sizeof(p)) && !strcmp(p, "/SHOT/DPF_20261215_102030_02.bmp"));
    CHECK(formatShotFileName("DPF", LogTime(), 0x3FA2910C, 0, p, sizeof(p)) && !strcmp(p, "/SHOT/DPF_3FA2910C_01.bmp"));
    CHECK(formatShotFileName("DPF", december(30), 1, 2, p, 20) == 0);
    constexpr uint16_t W = 1024, H = 600; std::vector<uint16_t> pixels(W * H); for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = static_cast<uint16_t>(i * 2654435761u >> 13);
    std::vector<char> memory(LogWriter::SHOT_CHUNK_BYTES); const auto rig = [&](RawBench &b) { b.writer.setShotMemory(memory.data()); b.clock(december(1)); };
    const auto shoot = [&](RawBench &b, const char *page, const LogTime &t) { return b.writer.startShot(pixels.data(), W, H, page, t); };
    { RawBench b; rig(b); b.run(1000); CHECK(shoot(b, "DPF", december(30)) && b.writer.hurry() && !shoot(b, "EGT", december(30))); // one at a time
      b.raw.on = true; b.feed(10000, 50); b.row(); b.raw.on = false; b.run(500);
      CHECK(b.writer.shotStatus == SdShotStatus::Saved && !b.writer.hurry() && b.raw.dropped == 0 && b.inOrder() == b.raw.made && !b.card.misuse && b.card.open[SHOT].empty());
      const std::string &f = b.card.files["/SHOT/DPF_20261215_102030.bmp"]; CHECK(f.size() == 66 + 2u * W * H && f[0] == 'B' && f[1] == 'M' && std::string(b.writer.shotName.load()) == "/SHOT/DPF_20261215_102030.bmp");
      bool same = f.size() == 66 + 2u * W * H; for (size_t y = 0; same && y < H; ++y) same = memcmp(&pixels[(H - 1 - y) * W], f.data() + 66 + y * 2 * W, 2 * W) == 0; CHECK(same);
      FILE *out = fopen("shot_test.bmp", "wb"); if (out) { fwrite(f.data(), 1, f.size(), out); fclose(out); }
      CHECK(shoot(b, "DPF", december(30))); b.run(10000); CHECK(b.card.files.count("/SHOT/DPF_20261215_102030_02.bmp") == 1);
      CHECK(shoot(b, "DPF", LogTime())); b.run(10000); CHECK(b.card.files.count("/SHOT/DPF_3FA2910C_01.bmp") == 1);
      CHECK(shoot(b, "\xEF\x81\x93  Masina", december(30))); b.run(10000); CHECK(b.card.files.count("/SHOT/Masina_20261215_102030.bmp") == 1);
      LogFileInfo info; CHECK(!parseLogFileName("DPF_20261215_102030.bmp", info)); }
    { RawBench b; rig(b); b.card.present = false; CHECK(shoot(b, "DPF", december(1))); b.run(1000); CHECK(b.writer.shotStatus == SdShotStatus::NoCard); CHECK(shoot(b, "DPF", december(1))); }
    { RawBench b; rig(b); b.card.free = LogWriter::MIN_FREE_BYTES + 1000; CHECK(shoot(b, "DPF", december(1))); b.run(1000); CHECK(b.writer.shotStatus == SdShotStatus::Full && b.card.files.empty()); }
    { RawBench b; rig(b); b.raw.on = true; b.feed(2000, 20); b.card.failCreate = true; CHECK(shoot(b, "DPF", december(1))); b.feed(3000, 20); b.raw.on = false; b.run(500); // no /SHOT: only the picture fails
      CHECK(b.writer.shotStatus == SdShotStatus::Error && b.status() != SdLogStatus::Error && b.card.mounts == 1 && b.raw.dropped == 0 && b.inOrder() == b.raw.made); }
    for (size_t fail = 0; fail < 34; fail += 3) { RawBench b; rig(b); b.run(1000); CHECK(shoot(b, "DPF", december(1))); b.card.failAfter = fail; b.run(20000); // 1 header + 30 parts
      CHECK(b.writer.shotStatus == (fail >= 31 ? SdShotStatus::Saved : SdShotStatus::Error) && b.card.open[SHOT].empty() && !b.card.misuse);
      b.card.failAfter = SIZE_MAX; b.run(60000); CHECK(shoot(b, "DPF", december(2))); b.run(10000); CHECK(b.writer.shotStatus == SdShotStatus::Saved); }
}
// ---- The Card page: count and delete
static SdFileTotals of(const LogWriter &w, SdFiles k) { return w.totals[static_cast<size_t>(k)]; }
struct FilesBench : RawBench {
    std::vector<char> memory = std::vector<char>(LogWriter::SHOT_CHUNK_BYTES); std::vector<uint16_t> pixels = std::vector<uint16_t>(1024 * 600);
    const std::set<std::string> foreign = {"/LOG/notes.txt", "/LOG/CAN_x.log", "/LOG/CAN_20261315_101010.log", "/LOG/20261215_081502.csv.bak", "/LOG/LOG1.csv", "/SHOT/holiday.bmp", "/SHOT/DPF_20261215.bmp",
        "/SHOT/DPF_20261215_102030_01.bmp", "/SHOT/20261215_102030.bmp", "/SHOT/DPF_20261215_102030.png", "/SHOT/20261214_081502.csv", "/LOG/DPF_20261215_102030.bmp", "/MUSIC/LOG00001.csv", "/20261214_081502.csv"};
    FilesBench() {
        writer.setShotMemory(memory.data()); for (const auto &f : foreign) card.files[f] = "owner";
        for (int d = 1; d < 13; ++d) { char n[64]; snprintf(n, sizeof(n), "202612%02d_081502", d); old(n); snprintf(n, sizeof(n), "/LOG/CAN_202612%02d_081502.log", d); card.files[n] = std::string(5000, 'c'); snprintf(n, sizeof(n), "/SHOT/DPF_202612%02d_081502.bmp", d); card.files[n] = std::string(3000, 'p'); }
        card.files["/LOG/LOG00012.csv"] = "v\n"; card.files["/LOG/CAN_3FA2910C_01.log"] = "c"; card.files["/SHOT/EGT_3FA2910C_01.bmp"] = "p"; card.files["/SHOT/EGT_20261201_010101_02.bmp"] = "p";
    }
    bool owners() const { for (const auto &f : foreign) if (!card.files.count(f) || card.files.at(f) != "owner") return false; return true; }
    size_t count(const char *prefix) const { size_t n = 0; for (const auto &f : card.files) n += f.first.compare(0, strlen(prefix), prefix) == 0 && !foreign.count(f.first); return n; }
    bool scan() { const bool ok = writer.startFiles(SdFiles::Logs, nullptr); run(15000); return ok && writer.filesStatus == SdFilesStatus::Ready; }
    bool remove(SdFiles k) { const SdFileTotals t = of(writer, k); const bool ok = writer.startFiles(k, &t); run(20000); return ok; }
};
static void testCardFiles() {
    for (const char *n : {"CAN_20261215_102030.log", "can_20261215_102030.LOG", "CAN_3FA2910C_01.log", "CAN_3FA2910C_999.log"}) CHECK(isCaptureFileName(n));
    for (const char *n : {"", "CAN_", "CAN_20261315_102030.log", "CAN_3FA2910C_1.log", "CAN_3FA2910C_00.log", "CAN_3FA2910C_01.log2", "CAN_3FA2910G_01.log", "XAN_3FA2910C_01.log", "20261215_081502.csv", "CAN_ 3FA291_001.log", "CAN_+3FA2910_01.log"}) CHECK(!isCaptureFileName(n));
    for (const char *n : {"DPF_20261215_102030.bmp", "Ascultare_20261215_102030_50.bmp", "Dash_3FA2910C_01.bmp", "dpf_20261215_102030.BMP", "EGT_20261215_01.bmp"}) CHECK(isShotFileName(n)); // the last: a random number without letters
    for (const char *n : {"", "_20261215_102030.bmp", "DPF_20261215_102030_01.bmp", "DPF_20261232_102030.bmp", "DPF_2026121_5102030.bmp", "DPF_20261215_102030.bmp.bmp", "DPF 1_20261215_102030.bmp", "Abcdefghijklmnop_20261215_102030.bmp", "DPF_3FA2910C_00.bmp", "DPF_3FA2910C.bmp", "DPF_-FA2910C_01.bmp"}) CHECK(!isShotFileName(n));
    { FilesBench b; b.clock(december(1)); b.run(5000); CHECK(b.scan() && b.owners());
      CHECK(of(b.writer, SdFiles::Captures).files == 13 && of(b.writer, SdFiles::Captures).kilobytes == 59 && of(b.writer, SdFiles::Shots).files == 14 && of(b.writer, SdFiles::Shots).kilobytes == 36);
      const size_t logs = b.count("/LOG/2") + b.count("/LOG/LOG"); CHECK(of(b.writer, SdFiles::Logs).files == logs && logs > 10 && b.writer.totalMb == 32768);
      CHECK(b.remove(SdFiles::Shots) && b.writer.deleteResult == SdDeleteResult::Done && b.writer.deleted == 14 && b.count("/SHOT/") == 0 && b.count("/LOG/CAN") == 13 && b.owners() && of(b.writer, SdFiles::Shots).files == 0);
      CHECK(b.remove(SdFiles::Captures) && b.count("/LOG/CAN") == 0 && b.count("/LOG/2") + b.count("/LOG/LOG") == logs && b.owners() && !b.card.misuse);
      CHECK(b.remove(SdFiles::Logs) && b.writer.deleted == logs && b.count("/LOG/") <= 1 && b.owners() && !b.card.misuse); b.run(70000, 1000); CHECK(b.card.all("EV").find("sterse de utilizator: 14 fisiere (poze)") != std::string::npos); }
    { FilesBench b; b.clock(december(1)); b.raw.on = true; b.raw.made = 99; b.row(); b.feed(8000, 20); const std::string log = b.writer.name.load(), raw = b.writer.rawName.load(); CHECK(log.size() > 5 && raw.size() > 5); // being written
      b.scan(); CHECK(of(b.writer, SdFiles::Captures).files == 14 && of(b.writer, SdFiles::Captures).freeFiles == 13 && of(b.writer, SdFiles::Logs).freeFiles + 2 == of(b.writer, SdFiles::Logs).files); // rows and events
      SdFileTotals t = of(b.writer, SdFiles::Captures); CHECK(b.writer.startFiles(SdFiles::Captures, &t) && !b.writer.startFiles(SdFiles::Captures, &t)); for (int i = 0; i < 100 && b.writer.deleted == 0; ++i) b.feed(250, 20); const uint32_t begun = b.writer.deleted;
      b.raw.on = false; b.run(500); b.raw.on = true; b.feed(500, 20); const std::string second = b.writer.rawName.load(); b.raw.on = false; b.run(20000); // two captures end during the deletion
      CHECK(begun > 0 && begun < 13 && second != raw && b.card.files.count(raw) && b.card.files.count(second) && b.count("/LOG/CAN") == 2 && b.writer.deleted == 13 && b.raw.dropped == 0);
      b.remove(SdFiles::Logs); CHECK(b.card.files.count(log) == 1 && b.owners() && !b.card.misuse); b.row(); b.run(6000); CHECK(b.status() == SdLogStatus::Writing); }
    { FilesBench b; b.clock(december(1)); b.run(5000); b.scan(); SdFileTotals t = of(b.writer, SdFiles::Shots); b.card.files["/SHOT/Trip_20261215_101010.bmp"] = "new"; // not confirmed
      CHECK(b.writer.startFiles(SdFiles::Shots, &t)); b.run(20000); CHECK(b.writer.deleteResult == SdDeleteResult::Changed && b.count("/SHOT/") == 15 && b.writer.deleted == 0 && of(b.writer, SdFiles::Shots).files == 15); }
    { FilesBench b; b.card.free = LogWriter::MIN_FREE_BYTES - 1; b.clock(december(1)); b.run(60000); CHECK(b.status() == SdLogStatus::Full && !b.card.mounted); // a full card can still be emptied
      CHECK(b.scan()); CHECK(!b.card.mounted && of(b.writer, SdFiles::Captures).files == 13); b.card.freedPerRemove = 5000000; CHECK(b.remove(SdFiles::Captures)); CHECK(b.count("/LOG/CAN") == 0 && (b.status() == SdLogStatus::Ready || b.status() == SdLogStatus::Writing) && !b.card.misuse); b.row(); b.run(6000); CHECK(b.status() == SdLogStatus::Writing); }
    { FilesBench b; b.card.present = false; b.run(1000); const int mounts = b.card.mounts; CHECK(b.writer.startFiles(SdFiles::Logs, nullptr)); b.run(1000); CHECK(b.writer.filesStatus == SdFilesStatus::NoCard && b.card.mounts == mounts + 1);
      b.card.present = true; CHECK(b.scan()); b.card.present = false; SdFileTotals t = of(b.writer, SdFiles::Shots); b.writer.startFiles(SdFiles::Shots, &t); b.run(20000); CHECK(!b.writer.filesBusy() && b.writer.filesStatus != SdFilesStatus::Ready && b.writer.deleteResult == SdDeleteResult::Partial && !b.card.misuse); }
    { FilesBench b; b.clock(december(1)); b.run(5000); b.scan(); b.card.failRemove.insert("/SHOT/DPF_20261205_081502.bmp"); b.remove(SdFiles::Shots); CHECK(b.writer.deleteResult == SdDeleteResult::Partial && b.writer.deleted == 13 && of(b.writer, SdFiles::Shots).files == 1); }
    int ranOut = 0;
    for (int steps = 0; steps < 40; ++steps) { FilesBench b; for (int i = 0; i < 90; ++i) { char n[64]; snprintf(n, sizeof(n), "/SHOT/note%02d.txt", i); b.card.files[n] = "x"; } // a row takes the last space while the pictures are counted
      b.card.free = LogWriter::MIN_FREE_BYTES + 2ULL * 1024 * 600 + 200; b.clock(december(1)); b.run(5000); b.row(); b.run(steps * 250, 250);
      CHECK(b.writer.startShot(b.pixels.data(), 1024, 600, "DPF", december(40))); b.run(120000, 50); ranOut += b.writer.shotStatus == SdShotStatus::Full; CHECK(b.writer.shotStatus != SdShotStatus::Busy); CHECK(b.scan() && !b.card.misuse); }
    CHECK(ranOut > 3);
    { FilesBench b; b.card.noShots = true; b.clock(december(1)); b.run(5000); CHECK(b.scan() && of(b.writer, SdFiles::Shots).files == 0 && of(b.writer, SdFiles::Captures).files == 13); }
    { FilesBench b; b.clock(december(1)); b.run(5000); for (int i = 0; i < 35; ++i) { char n[64]; snprintf(n, sizeof(n), "/SHOT/Dash_20261101_0101%02d.bmp", i); b.card.files[n] = "p"; } // 49 pictures
      const auto shoot = [&]() { const bool ok = b.writer.startShot(b.pixels.data(), 1024, 600, "DPF", december(40)); b.writer.startFiles(SdFiles::Logs, nullptr); b.run(25000); return ok; }; // counted at the same time
      CHECK(shoot() && b.writer.shotStatus == SdShotStatus::Saved && b.count("/SHOT/") == 50 && b.writer.filesStatus == SdFilesStatus::Ready && of(b.writer, SdFiles::Shots).files == 50);
      CHECK(shoot() && b.writer.shotStatus == SdShotStatus::Limit && b.count("/SHOT/") == 50 && b.owners()); b.remove(SdFiles::Shots); CHECK(shoot() && b.writer.shotStatus == SdShotStatus::Saved && !b.card.misuse); }
}
static void testRawNames() { // never in the cleanup
    LogFileInfo info; char path[LOG_NAME_SIZE];
    CHECK(formatCaptureFileName(december(30), 1, 1, path, sizeof(path)) == 28 && !parseLogFileName(path + 5, info));
    CHECK(formatCaptureFileName(LogTime(), 0x3FA2910C, 1, path, sizeof(path)) && !strcmp(path, "/LOG/CAN_3FA2910C_01.log") && !parseLogFileName(path + 5, info));
    RawBench b; for (int i = 0; i < 30; ++i) { char n[40]; snprintf(n, sizeof(n), "/LOG/CAN_202001%02d_101010.log", i + 1); b.card.files[n] = "$"; }
    b.card.files["/LOG/CAN_20200101_101010.log"] = "$"; b.old("20200101_101010"); for (int d = 1; d < 13; ++d) { char n[32]; snprintf(n, sizeof(n), "202001%02d_111111", d + 10); b.old(n); }
    b.clock(december(1)); b.run(20000, 1000); CHECK(b.neither("20200101_101010") && b.captures().size() == 30);
}
#else
static void testDisabled() {
    CHECK(!sdLogger.begin(1));
    CHECK(!sdLogger.setClock(LogTime(), true));
    CHECK(!sdLogger.row(LogRow()) && !sdLogger.event(LogTime(), "OBD", "x"));
    CHECK(sdLogger.status() == SdLogStatus::Disabled);
    EQUAL(sdLogger.fileName(), "-");
    CHECK(sdLogger.linesWritten() == 0 && sdLogger.linesDropped() == 0 && sdLogger.freeMegabytes() == 0);
}
#endif

int main() {
    testHeader(); testOilColumn(); testExtras(); testOwnValues(); testEveryColumn(); testTime(); testNumbers(); testMissing(); testUnconfirmed();
    testText(); testLimits(); testFileNames(); testParseFileName(); testCalendar(); testLocale();
#if DASH_SD_LOG
    testNormalRun(); testFlushTiming(); testEventsOnly(); testLateCard(); testBufferOverflow();
    testRemovedWhileWriting(); testWriteErrors(); testFull(); testRotation(); testFirstEvent(); testNumbering();
    testNameStaysReadable();
    testSevenDays(); testUntrustedClock(); testKeepNewest(); testEventsOnlySessions(); testFutureAndForeign(); testLoneFiles();
    testCurrentSession(); testFullCard(); testRemoveFails(); testCleanupPacing(); testCleanupInterrupted();
    testRawFile(); testRawRotation(); testRawProblems(); testRawBlocks(); testShot(); testCardFiles(); testRawNames();
#else
    testDisabled();
#endif
    printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
