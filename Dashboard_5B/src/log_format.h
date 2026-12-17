#pragma once

#include <stddef.h>
#include <stdint.h>

#include "dpf_analysis.h"
#include "obd_client.h"
#include "obd_extra.h"

/*
 * CSV format of the log. No Arduino: it is
 * tested on a PC (tests/test_log_format.cpp).
 *
 * Separator ";" and decimal comma, so that the file opens directly in Excel
 * on a Romanian Windows. A missing value is an empty cell, never 0; the
 * definite reason is in the "parametri_lipsa" (missing parameters) column,
 * for example "cere_sesiune:funingine_masurata_g" (needs session: measured
 * soot). While a reply is still awaited, the cell is empty and has no reason.
 *
 * Columns with the "_neconfirmat" (unconfirmed) suffix only have identifiers found on
 * forums. The others can also come from such a source (EGT 3 and EGT 4); their name
 * then appears on that row in the "surse_neconfirmate" (unconfirmed sources) column.
 *
 * In texts, line ends and TAB become spaces, other control
 * characters are removed, and anything that is not ASCII becomes
 * "?". A log row is therefore always a single line of the file.
 */

struct LogTime {
    uint32_t uptimeMs = 0;
    bool rtcValid = false; // false: date and time are missing, uptimeMs remains
    uint16_t year = 0;
    uint8_t month = 0, day = 0, hour = 0, minute = 0, second = 0;
};

struct LogRow {
    LogTime time;
    ObdReading readings[static_cast<size_t>(ObdSignal::Count)];
    uint8_t dpfLevel = 0;         // the level from dpf_analysis
    char dpfReason[64] = "";      // the first reason
    uint32_t canFrames = 0, canErrors = 0;
    uint32_t requests = 0, responses = 0;
    float rpmPerKmh = 0;          // the measured ratio; 0 = empty cell
    uint8_t gear = 0;             // calculated gear; 0 = empty cell
    bool automatic = false;       // V13.7: which gearbox it was calculated for
    // V13.9: read from the instrument cluster and from the gearbox, not confirmed on our cars.
    static constexpr int16_t NO_BYTE = -1;   // empty cell
    static constexpr uint8_t GEAR_REVERSE = 0xFE;
    bool hasClusterOil = false;
    float clusterOilC = 0;
    int16_t gearRaw = NO_BYTE, clutch1Raw = NO_BYTE, clutch2Raw = NO_BYTE; // the byte as received
    uint8_t gearShown = 0;        // on the screen: 1-7, GEAR_REVERSE, or 0 = empty cell
    // 22 14F5 and our offset for it (src/dpf_raw.h), raw numbers without a unit.
    bool hasRawPressure = false, hasRawOffset = false; // false = empty cell
    int16_t rawPressure = 0, rawOffset = 0;
    ObdExtraData extras[OBD_EXTRA_COUNT]; // V12.8, length 0 = empty cells
    // V13.5: known without asking the ECU for anything more.
    static constexpr uint32_t NO_AGE = UINT32_MAX;                        // empty cell
    uint32_t airAgeMs = NO_AGE, lambdaAgeMs = NO_AGE, loadAgeMs = NO_AGE; // the readings of the consumption
    uint8_t page = 0;                          // PageId, on the screen
    uint32_t tripM = 0;                        // the trip that runs now
    float tripFuelG = 0, tripFuelM = 0;        // and the distance for which the fuel is known
    bool hasFuelNow = false;                   // false = empty cell
    float fuelNowGs = 0;                       // as on the screen, before the change to l/100 km or l/h
    float pictures = 0;                        // on the screen, each second
};

// Sizes large enough for any content, including the terminating zero; checked
// in the tests. Event: for a text of at most LOG_EVENT_TEXT characters.
constexpr size_t LOG_LINE_SIZE = 2816;
constexpr size_t LOG_NAME_SIZE = 40;
constexpr size_t LOG_EVENT_TYPE = 16;  // including the terminating zero
constexpr size_t LOG_EVENT_TEXT = 192; // including the terminating zero

// The header and the data row, ending in "\n". They return the length; 0 = does not fit.
size_t formatLogHeader(char *out, size_t size);
size_t formatLogRow(const LogRow &row, char *out, size_t size);
// The events file: data;ora;uptime_s;tip;text (date;time;uptime_s;type;text)
size_t formatLogEventHeader(char *out, size_t size);
size_t formatLogEvent(const LogTime &time, const char *type, const char *text, char *out, size_t size);
// Short unique name, for example "/LOG/20261215_081502.csv" or "/LOG/LOG00012.csv".
// The events have the same name with the "_EV" suffix: "/LOG/20261215_081502_EV.csv".
size_t formatLogFileName(const LogTime &time, uint32_t number, bool events, char *out, size_t size);
// Raw CAN capture: "/LOG/CAN_20261215_102030.log". Without a date the random number of
// this start and a counter: "/LOG/CAN_3FA2910C_01.log". parseLogFileName() refuses these
// names, so the cleanup never deletes a capture.
size_t formatCaptureFileName(const LogTime &time, uint32_t boot, uint32_t number, char *out, size_t size);
// Only names (without folder) that formatCaptureFileName() can produce.
bool isCaptureFileName(const char *name);
// FAT does not tell capital letters from small ones.
bool sameFileName(const char *a, const char *b);
// The number in a name without a folder, "LOG00012.csv"
// or "LOG00012_EV.csv". false for any other file.
bool parseLogFileNumber(const char *name, uint32_t &number);
// The date and time can be used (valid RTC and possible values).
bool logTimeHasDate(const LogTime &time);

// For deleting the old logs.
struct LogFileInfo {
    bool dated = false;  // the name has a date: "time"; otherwise "number"
    bool events = false; // the "_EV" suffix
    uint32_t number = 0;
    LogTime time;
};
// Only names (without a folder) that formatLogFileName can
// really produce, not case sensitive. false for any other file.
bool parseLogFileName(const char *name, LogFileInfo &info);
// logTimeHasDate and a day that exists in that month.
bool logTimeIsReal(const LogTime &time);
// Seconds since 2000-01-01 00:00:00. Only for a real date.
int64_t logTimeSeconds(const LogTime &time);
// The __DATE__ form, for example "Dec  4 2026"; the time stays 00:00:00.
bool parseBuildDate(const char *date, LogTime &time);
