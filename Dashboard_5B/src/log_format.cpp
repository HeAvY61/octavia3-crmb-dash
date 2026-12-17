#include "log_format.h"

#include "calendar.h"

#include <initializer_list>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

constexpr size_t SIGNAL_COUNT = static_cast<size_t>(ObdSignal::Count);
// The signals from here on came after the columns were fixed: they are at the end of the row.
constexpr size_t FIRST_LATE_SIGNAL = static_cast<size_t>(ObdSignal::OilTempUds);

struct Column {
    ObdSignal signal;
    const char *name;     // with the unit of measure
    uint8_t decimals;     // the raw step of the source, not the on-screen rounding
    bool unconfirmed;     // only has identifiers found on forums
};

// In ObdSignal order. A new signal without a row here does not compile.
constexpr Column COLUMNS[] = {
    {ObdSignal::Rpm, "turatie_rpm", 2, false},
    {ObdSignal::Speed, "viteza_kmh", 0, false},
    {ObdSignal::EngineLoad, "sarcina_motor_pct", 1, false},
    {ObdSignal::CoolantTemp, "lichid_racire_C", 0, false},
    {ObdSignal::ManifoldPressure, "presiune_admisie_kPa", 0, false},
    {ObdSignal::IntakeAirTemp, "aer_admisie_C", 0, false},
    {ObdSignal::AmbientPressure, "presiune_ambientala_kPa", 0, false},
    {ObdSignal::EcuVoltage, "tensiune_ecu_V", 3, false},
    {ObdSignal::OilTemp, "ulei_motor_C", 0, false},
    {ObdSignal::DtcCount, "erori_motor_nr", 0, false},
    {ObdSignal::TorquePercent, "cuplu_pct", 0, false},
    {ObdSignal::TorqueReference, "cuplu_referinta_Nm", 0, false},
    {ObdSignal::SootCalculated, "funingine_calculata_g", 2, true},
    {ObdSignal::SootMeasured, "funingine_masurata_g", 2, true},
    {ObdSignal::AshVolume, "cenusa_volum_l", 3, false},
    {ObdSignal::AshMass, "cenusa_masa_g", 2, true},
    {ObdSignal::DpfPressure, "presiune_dpf_hPa", 1, false},
    {ObdSignal::DpfPressureOffset, "offset_presiune_dpf_hPa", 1, false},
    {ObdSignal::DpfDistance, "distanta_regenerare_km", 3, true},
    {ObdSignal::RegenLock, "blocare_regenerare_cod", 0, true},
    {ObdSignal::Egt1, "egt1_C", 1, false},
    {ObdSignal::Egt3, "egt3_C", 1, false},
    {ObdSignal::Egt4, "egt4_C", 1, false},
    {ObdSignal::OilTempUds, "ulei_motor_22_11BE_C", 1, true}, // V13
};
static_assert(sizeof(COLUMNS) / sizeof(COLUMNS[0]) == SIGNAL_COUNT,
              "Every ObdSignal needs a name in the log");

constexpr bool columnsInOrder() {
    for (size_t i = 0; i < SIGNAL_COUNT; ++i) {
        if (static_cast<size_t>(COLUMNS[i].signal) != i || COLUMNS[i].name == nullptr) return false;
    }
    return true;
}
static_assert(columnsInOrder(), "COLUMNS must be in ObdSignal order");

// In DpfLevel order.
constexpr const char *LEVELS[] = {
    "OK", "Date insuficiente", "Atentie", "Regenerare necesara", "Regenerare probabila", "Critic"
};
static_assert(sizeof(LEVELS) / sizeof(LEVELS[0]) == static_cast<size_t>(DpfLevel::Critical) + 1 &&
              static_cast<uint8_t>(DpfLevel::Ok) == 0 && static_cast<uint8_t>(DpfLevel::Unknown) == 1 &&
              static_cast<uint8_t>(DpfLevel::Attention) == 2 && static_cast<uint8_t>(DpfLevel::RegenNeeded) == 3 &&
              static_cast<uint8_t>(DpfLevel::RegenActive) == 4, "LEVELS must follow DpfLevel");

constexpr float VALUE_LIMIT = 1e9f; // above: an implausible value, not a measurement

// Why a value is definitely missing; nullptr = has a value or is still awaited.
const char *missingReason(const ObdReading &reading) {
    switch (reading.state) {
        case ObdState::NoIdentifier: return "fara_identificator";
        case ObdState::Unsupported: return "refuzat";
        case ObdState::NeedsSession: return "cere_sesiune";
        case ObdState::NoReply: return "fara_raspuns";
        case ObdState::Value:
            // The comparison is also false for NaN.
            return reading.value > -VALUE_LIMIT && reading.value < VALUE_LIMIT ? nullptr : "valoare_invalida";
        case ObdState::Waiting: break;
    }
    return nullptr;
}
bool hasValue(const ObdReading &reading) {
    return reading.state == ObdState::Value && missingReason(reading) == nullptr;
}
constexpr const char *REASONS[] = {
    "fara_identificator", "refuzat", "cere_sesiune", "fara_raspuns", "valoare_invalida"
};

// V12.8: these answers are also written as bytes, until they are checked on the car.
struct RawColumn {
    ObdExtra source;
    const char *name;
};
constexpr RawColumn RAW_COLUMNS[] = {
    {ObdExtra::Egr, "raspuns_01_69_hex"},
    {ObdExtra::ChargeAir, "raspuns_01_77_hex"},
    {ObdExtra::Aftertreatment, "raspuns_01_8B_hex"},
    {ObdExtra::Lambda, "raspuns_01_34_hex"},      // V12.9
    {ObdExtra::LambdaScale, "raspuns_01_4F_hex"},
};
// V13.3, after all the others. Not seen on the car yet.
constexpr RawColumn STUDY_RAW_COLUMNS[] = {
    {ObdExtra::Coolant2, "raspuns_01_67_hex"},
    {ObdExtra::Lambda2, "raspuns_01_35_hex"},
};

constexpr const char *OWN_COLUMNS = ";vechime_aer_s;vechime_lambda_s;vechime_sarcina_s;pagina_nr"
                                    ";trip_distanta_m;trip_motorina_g;trip_metri_cu_motorina;consum_acum_g_s;imagini_pe_s" // V13.5
                                    ";raspuns_01_24_hex;cutie" // V13.7
                                    ";ulei_bord_714_202F_C_neconfirmat;cutie_7E1_3816_brut_neconfirmat;treapta_afisata" // V13.9
                                    ";ambreiaj1_7E1_102B_brut_neconfirmat;ambreiaj2_7E1_102C_brut_neconfirmat";

// FAT is not case sensitive.
char upper(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; }

bool sameIgnoringCase(const char *a, const char *b) {
    while (*a != '\0' && upper(*a) == upper(*b)) { ++a; ++b; }
    return upper(*a) == upper(*b);
}

// Exactly "count" digits.
bool digitsAt(const char *s, uint8_t count, uint32_t &value) {
    value = 0;
    for (uint8_t i = 0; i < count; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        value = value * 10 + static_cast<uint32_t>(s[i] - '0');
    }
    return true;
}

bool same(const char *a, const char *b) {
    while (*a != '\0' && *a == *b) { ++a; ++b; }
    return *a == *b;
}

// Writes into a fixed buffer. If something does not fit, the result is 0.
class Csv {
public:
    Csv(char *out, size_t size) : out_(out), size_(out == nullptr ? 0 : size) {}

    void put(char c) {
        if (length_ + 1 < size_) out_[length_++] = c;
        else full_ = true;
    }
    void raw(const char *s) { while (*s != '\0') put(*s++); }
    void next() { put(';'); }
    // At least "digits" digits, with leading zeros.
    void integer(uint64_t value, uint8_t digits = 1) {
        char reversed[20];
        uint8_t count = 0;
        do { reversed[count++] = static_cast<char>('0' + value % 10); value /= 10; } while (value > 0);
        while (count < digits) reversed[count++] = '0';
        while (count > 0) put(reversed[--count]);
    }
    // No printf: it does not depend on the locale and does not write "-0,0".
    void number(float value, uint8_t decimals) {
        uint32_t scale = 1;
        for (uint8_t i = 0; i < decimals; ++i) scale *= 10;
        const double magnitude = value < 0 ? -static_cast<double>(value) : static_cast<double>(value);
        const uint64_t scaled = static_cast<uint64_t>(magnitude * scale + 0.5);
        if (value < 0 && scaled > 0) put('-');
        integer(scaled / scale);
        if (decimals == 0) return;
        put(',');
        integer(scaled % scale, decimals);
    }
    void bytes(const uint8_t *data, uint8_t length) { // "73 01 0A"
        for (uint8_t i = 0; i < length; ++i) {
            if (i > 0) put(' ');
            put("0123456789ABCDEF"[data[i] >> 4]);
            put("0123456789ABCDEF"[data[i] & 0x0F]);
        }
    }
    // Arbitrary text: quoted if needed. The leading space keeps Excel
    // from taking text that starts with =, +, - or @ for a formula.
    void text(const char *s) {
        if (s == nullptr) return;
        bool quoted = false;
        for (const char *p = s; *p != '\0'; ++p) quoted = quoted || *p == ';' || *p == '"';
        if (quoted) put('"');
        bool first = true;
        for (const char *p = s; *p != '\0'; ++p) {
            const unsigned char c = static_cast<unsigned char>(*p);
            char shown = static_cast<char>(c);
            if (c == '\r' && p[1] == '\n') continue;
            if (c == '\n' || c == '\r' || c == '\t') shown = ' ';
            else if (c < 0x20 || c == 0x7F) continue;
            else if (c > 0x7F) shown = '?';
            if (first && (shown == '=' || shown == '+' || shown == '-' || shown == '@')) put(' ');
            first = false;
            if (shown == '"') put('"');
            put(shown);
        }
        if (quoted) put('"');
    }
    void time(const LogTime &time) { // the first three columns
        if (logTimeHasDate(time)) {
            integer(time.year, 4); put('-'); integer(time.month, 2); put('-'); integer(time.day, 2);
            next();
            integer(time.hour, 2); put(':'); integer(time.minute, 2); put(':'); integer(time.second, 2);
        } else {
            next();
        }
        next();
        const uint32_t tenths = time.uptimeMs / 100;
        integer(tenths / 10); put(','); integer(tenths % 10);
    }
    size_t finish() {
        if (size_ == 0) return 0;
        if (full_) length_ = 0;
        out_[length_] = '\0';
        return length_;
    }

private:
    char *out_;
    size_t size_;
    size_t length_ = 0;
    bool full_ = false;
};

} // namespace

bool logTimeHasDate(const LogTime &time) {
    return time.rtcValid && time.year >= 2000 && time.year <= 2099 && time.month >= 1 && time.month <= 12 &&
           time.day >= 1 && time.day <= 31 && time.hour < 24 && time.minute < 60 && time.second < 60;
}

size_t formatLogHeader(char *out, size_t size) {
    Csv csv(out, size);
    csv.raw("data;ora;uptime_s");
    const auto signalNames = [&csv](size_t first, size_t end) {
        for (size_t i = first; i < end; ++i) {
            csv.next();
            csv.raw(COLUMNS[i].name);
            if (COLUMNS[i].unconfirmed) csv.raw("_neconfirmat");
        }
    };
    signalNames(0, FIRST_LATE_SIGNAL);
    csv.raw(";nivel_dpf;motiv_dpf;parametri_lipsa;surse_neconfirmate"
            ";cadre_can;erori_can;cereri_obd;raspunsuri_obd;rpm_pe_kmh;treapta"
            ";presiune_dpf_14F5_brut_neconfirmat;offset_dpf_14F5_brut_neconfirmat");
    const auto extraNames = [&csv](uint8_t first, uint8_t end) {
        for (uint8_t i = first; i < end; ++i) {
            csv.next();
            csv.raw(extraValueName(i));
        }
    };
    extraNames(0, FIRST_STUDY_VALUE);
    for (const RawColumn &column : RAW_COLUMNS) {
        csv.next();
        csv.raw(column.name);
    }
    signalNames(FIRST_LATE_SIGNAL, SIGNAL_COUNT);
    extraNames(FIRST_STUDY_VALUE, EXTRA_VALUE_COUNT);
    for (const RawColumn &column : STUDY_RAW_COLUMNS) {
        csv.next();
        csv.raw(column.name);
    }
    csv.raw(OWN_COLUMNS);
    csv.put('\n');
    return csv.finish();
}

size_t formatLogRow(const LogRow &row, char *out, size_t size) {
    Csv csv(out, size);
    csv.time(row.time);
    const auto signalValues = [&csv, &row](size_t first, size_t end) {
        for (size_t i = first; i < end; ++i) {
            const ObdReading &reading = row.readings[i];
            csv.next();
            if (hasValue(reading)) csv.number(reading.value, COLUMNS[i].decimals);
        }
    };
    signalValues(0, FIRST_LATE_SIGNAL);
    csv.next();
    if (row.dpfLevel < sizeof(LEVELS) / sizeof(LEVELS[0])) csv.raw(LEVELS[row.dpfLevel]);
    csv.next();
    char reason[sizeof(row.dpfReason)]; // the terminating zero is guaranteed only in the copy
    for (size_t i = 0; i < sizeof(reason); ++i) reason[i] = i + 1 < sizeof(reason) ? row.dpfReason[i] : '\0';
    csv.text(reason);

    // "reason:parameter,parameter reason:parameter"
    csv.next();
    bool firstGroup = true;
    for (const char *wanted : REASONS) {
        bool open = false;
        for (size_t i = 0; i < SIGNAL_COUNT; ++i) {
            const char *why = missingReason(row.readings[i]);
            if (why == nullptr || !same(why, wanted)) continue;
            if (!open) {
                if (!firstGroup) csv.put(' ');
                csv.raw(wanted);
            }
            csv.put(open ? ',' : ':');
            csv.raw(COLUMNS[i].name);
            open = true;
            firstGroup = false;
        }
    }
    // Those already marked in the header are not repeated on every row.
    csv.next();
    bool open = false;
    for (size_t i = 0; i < SIGNAL_COUNT; ++i) {
        const ObdReading &reading = row.readings[i];
        if (!hasValue(reading) || reading.standard || COLUMNS[i].unconfirmed) continue;
        if (open) csv.put(',');
        csv.raw(COLUMNS[i].name);
        open = true;
    }
    for (uint32_t counter : {row.canFrames, row.canErrors, row.requests, row.responses}) {
        csv.next();
        csv.integer(counter);
    }
    // New columns are added at the end, so that old files stay comparable.
    csv.next();
    if (row.rpmPerKmh > 0 && row.rpmPerKmh < 1e6f) csv.number(row.rpmPerKmh, 2);
    csv.next();
    if (row.gear != 0) csv.integer(row.gear);
    csv.next();
    if (row.hasRawPressure) csv.number(row.rawPressure, 0);
    csv.next();
    if (row.hasRawOffset) csv.number(row.rawOffset, 0);
    const auto extraValues = [&csv, &row](uint8_t first, uint8_t end) {
        for (uint8_t i = first; i < end; ++i) {
            float value = 0;
            csv.next();
            if (extraValue(i, row.extras, value)) csv.number(value, extraValueDecimals(i));
        }
    };
    const auto rawAnswer = [&csv, &row](const RawColumn &column) {
        const ObdExtraData &answer = row.extras[static_cast<size_t>(column.source)];
        csv.next();
        csv.bytes(answer.data, answer.length);
    };
    extraValues(0, FIRST_STUDY_VALUE);
    for (const RawColumn &column : RAW_COLUMNS) rawAnswer(column);
    signalValues(FIRST_LATE_SIGNAL, SIGNAL_COUNT);
    extraValues(FIRST_STUDY_VALUE, EXTRA_VALUE_COUNT);
    for (const RawColumn &column : STUDY_RAW_COLUMNS) rawAnswer(column);

    const auto number = [&csv](float value, uint8_t decimals) {
        csv.next();
        if (value > -VALUE_LIMIT && value < VALUE_LIMIT) csv.number(value, decimals); // also false for NaN
    };
    for (uint32_t age : {row.airAgeMs, row.lambdaAgeMs, row.loadAgeMs}) {
        csv.next();
        if (age == LogRow::NO_AGE) continue;
        csv.integer(age / 1000);
        csv.put(',');
        csv.integer(age % 1000 / 100);
    }
    csv.next();
    csv.integer(row.page);
    csv.next();
    csv.integer(row.tripM);
    number(row.tripFuelG, 1);
    number(row.tripFuelM, 0);
    number(row.hasFuelNow ? row.fuelNowGs : NAN, 3);
    number(row.pictures, 1);
    const ObdExtraData &lambda = row.extras[static_cast<size_t>(ObdExtra::LambdaVoltage)];
    csv.next();
    csv.bytes(lambda.data, lambda.length);
    csv.next();
    csv.raw(row.automatic ? "automata" : "manuala");
    number(row.hasClusterOil ? row.clusterOilC : NAN, 0);
    const auto byte = [&csv](int16_t value) {
        csv.next();
        if (value != LogRow::NO_BYTE) csv.integer(static_cast<uint32_t>(value));
    };
    byte(row.gearRaw);
    csv.next();
    if (row.gearShown == LogRow::GEAR_REVERSE) csv.raw("R");
    else if (row.gearShown != 0) csv.integer(row.gearShown);
    byte(row.clutch1Raw);
    byte(row.clutch2Raw);
    csv.put('\n');
    return csv.finish();
}

size_t formatLogEventHeader(char *out, size_t size) {
    Csv csv(out, size);
    csv.raw("data;ora;uptime_s;tip;text\n");
    return csv.finish();
}

size_t formatLogEvent(const LogTime &time, const char *type, const char *text, char *out, size_t size) {
    Csv csv(out, size);
    csv.time(time);
    csv.next();
    csv.text(type);
    csv.next();
    csv.text(text);
    csv.put('\n');
    return csv.finish();
}

size_t formatLogFileName(const LogTime &time, uint32_t number, bool events, char *out, size_t size) {
    Csv name(out, size);
    name.raw("/LOG/");
    if (logTimeHasDate(time)) {
        name.integer(time.year, 4); name.integer(time.month, 2); name.integer(time.day, 2);
        name.put('_');
        name.integer(time.hour, 2); name.integer(time.minute, 2); name.integer(time.second, 2);
    } else {
        name.raw("LOG");
        name.integer(number, 5);
    }
    if (events) name.raw("_EV");
    name.raw(".csv");
    return name.finish();
}

bool logTimeIsReal(const LogTime &time) {
    return logTimeHasDate(time) && time.day <= daysInMonth(time.year, time.month);
}

int64_t logTimeSeconds(const LogTime &time) {
    return secondsSince2000({time.year, time.month, time.day, time.hour, time.minute, time.second});
}

bool parseBuildDate(const char *date, LogTime &time) {
    if (date == nullptr || strlen(date) != 11 || date[3] != ' ' || date[6] != ' ') return false;
    constexpr const char *MONTHS = "JanFebMarAprMayJunJulAugSepOctNovDec";
    LogTime parsed;
    for (uint8_t m = 0; m < 12; ++m) {
        if (memcmp(date, MONTHS + 3 * m, 3) == 0) parsed.month = static_cast<uint8_t>(m + 1);
    }
    uint32_t day = 0, year = 0;
    // A day below 10 has a leading space.
    if (!(date[4] == ' ' ? digitsAt(date + 5, 1, day) : digitsAt(date + 4, 2, day))) return false;
    if (!digitsAt(date + 7, 4, year)) return false;
    parsed.rtcValid = true;
    parsed.year = static_cast<uint16_t>(year);
    parsed.day = static_cast<uint8_t>(day);
    if (!logTimeIsReal(parsed)) return false;
    time = parsed;
    return true;
}

bool parseLogFileName(const char *name, LogFileInfo &info) {
    if (name == nullptr) return false;
    const size_t length = strlen(name);
    if (length >= LOG_NAME_SIZE) return false;
    LogFileInfo parsed;
    parsed.events = length >= 7 && sameIgnoringCase(name + length - 7, "_EV.CSV");
    if (parseLogFileNumber(name, parsed.number)) {
        if (parsed.number == 0) return false; // numbering starts at 1
    } else {
        uint32_t date = 0, clock = 0;
        if (length < 15 || !digitsAt(name, 8, date) || name[8] != '_' || !digitsAt(name + 9, 6, clock)) return false;
        LogTime &t = parsed.time;
        t.rtcValid = true;
        t.year = static_cast<uint16_t>(date / 10000);
        t.month = static_cast<uint8_t>(date / 100 % 100);
        t.day = static_cast<uint8_t>(date % 100);
        t.hour = static_cast<uint8_t>(clock / 10000);
        t.minute = static_cast<uint8_t>(clock / 100 % 100);
        t.second = static_cast<uint8_t>(clock % 100);
        if (!logTimeIsReal(t)) return false;
        parsed.dated = true;
    }
    // The name must be exactly the one the logger writes.
    char path[LOG_NAME_SIZE];
    formatLogFileName(parsed.time, parsed.number, parsed.events, path, sizeof(path));
    if (!sameIgnoringCase(path + 5, name)) return false; // after "/LOG/"
    info = parsed;
    return true;
}

size_t formatCaptureFileName(const LogTime &time, uint32_t boot, uint32_t number, char *out, size_t size) {
    const int length = logTimeHasDate(time) ?
        snprintf(out, size, "/LOG/CAN_%04u%02u%02u_%02u%02u%02u.log", time.year, time.month, time.day,
                 time.hour, time.minute, time.second) :
        snprintf(out, size, "/LOG/CAN_%08lX_%02lu.log", static_cast<unsigned long>(boot),
                 static_cast<unsigned long>(number));
    return length > 0 && static_cast<size_t>(length) < size ? static_cast<size_t>(length) : 0;
}

bool sameFileName(const char *a, const char *b) { return sameIgnoringCase(a, b); }

bool isCaptureFileName(const char *name) {
    if (name == nullptr || strlen(name) >= LOG_NAME_SIZE) return false;
    uint32_t date = 0, clock = 0;
    LogTime time;
    unsigned long boot = 0;
    unsigned number = 0;
    const size_t length = strlen(name);
    if (length == 23 && digitsAt(name + 4, 8, date) && digitsAt(name + 13, 6, clock)) {
        time.rtcValid = true;
        time.year = static_cast<uint16_t>(date / 10000);
        time.month = static_cast<uint8_t>(date / 100 % 100);
        time.day = static_cast<uint8_t>(date % 100);
        time.hour = static_cast<uint8_t>(clock / 10000);
        time.minute = static_cast<uint8_t>(clock / 100 % 100);
        time.second = static_cast<uint8_t>(clock % 100);
        if (!logTimeIsReal(time)) return false;
    } else if (length < 19 || length > 20 || sscanf(name + 4, "%8lx_%3u", &boot, &number) != 2 || number == 0) {
        return false;
    }
    char path[LOG_NAME_SIZE];
    formatCaptureFileName(time, static_cast<uint32_t>(boot), number, path, sizeof(path));
    return sameIgnoringCase(path + 5, name); // after "/LOG/"
}

bool parseLogFileNumber(const char *name, uint32_t &number) {
    const auto matches = [&](const char *s, const char *expected) {
        while (*expected != '\0' && upper(*s) == *expected) { ++s; ++expected; }
        return *s == '\0' && *expected == '\0';
    };
    if (name == nullptr || upper(name[0]) != 'L' || upper(name[1]) != 'O' || upper(name[2]) != 'G') return false;
    const char *p = name + 3;
    uint32_t value = 0;
    uint8_t digits = 0;
    for (; *p >= '0' && *p <= '9'; ++p) {
        if (++digits > 8) return false; // not a file written by us
        value = value * 10 + static_cast<uint32_t>(*p - '0');
    }
    if (digits < 5 || !(matches(p, ".CSV") || matches(p, "_EV.CSV"))) return false;
    number = value;
    return true;
}
