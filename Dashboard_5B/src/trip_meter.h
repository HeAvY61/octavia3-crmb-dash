#pragma once

#include <stdint.h>

/*
 * V12.9: the trip, from what the board already reads: distance, engine running time,
 * average speed and an ESTIMATED consumption.
 *
 * Distance: the speed added up over time. The ECU gives whole km/h, so half a km/h is
 * added while moving: on the drive of 2026-12-15 this gives 8.16 km, and the ECU counted
 * 8.18 km (7.93 km without it).
 *
 * Consumption: this ECU does not announce the fuel rate (01 5E), so it is calculated from
 * the air flow (01 10) and lambda (01 34, or 01 24 where the ECU has that one): fuel = air / (14.5 * lambda). Never compared
 * with the on-board computer yet. Where lambda is at the end of its scale the real fuel is
 * lower, so the result is then only an upper limit.
 *
 * No Arduino dependency: tests/test_trip_meter.cpp.
 */

// What is kept without power. Only 4-byte fields, so that it can be stored as bytes.
struct TripData {
    uint32_t distanceM = 0;
    uint32_t runningS = 0;
    uint32_t startSec = 0;  // seconds since 2000; 0 = not known
    uint32_t lastSec = 0;   // the last moment with the engine running
    float fuelG = 0;        // only where air flow and lambda were known
    float fuelM = 0;        // the distance for fuelG
    float fuelS = 0;        // the time for fuelG
    float limitS = 0;       // of fuelS, with lambda at the end of its scale
};

struct TripInput {
    uint32_t nowMs = 0;
    uint32_t clockSec = 0;  // seconds since 2000; 0 = the clock is not trusted
    bool running = false;   // the ECU answers and reports more than 0 rpm
    bool hasSpeed = false;
    float speed = 0;        // km/h
    uint32_t speedAtMs = 0; // the same time again is the same reading
    bool hasFuel = false;   // air flow and lambda are both known
    float airGs = 0;
    float lambda = 0;
    bool lambdaFull = false;
    bool fuelCut = false;   // engine load 0 while driving, when that air flow was read
    uint32_t airAtMs = 0;
};

// V13: one object for each trip on the Trip page, all with the same readings.
class TripMeter {
public:
    // automatic: starts again by itself after NEW_TRIP_S; otherwise only with reset().
    explicit TripMeter(bool automatic = true) : automatic_(automatic) {}

    static constexpr uint32_t NEW_TRIP_S = 7200;  // engine stopped for longer: a new trip
    static constexpr uint32_t SAVE_MS = 300000;   // while driving
    static constexpr uint32_t SAVE_STANDING_MS = 60000; // the car has just stopped: the board may
                                                        // lose power together with the ignition
    static constexpr uint32_t STOPPED_MS = 60000; // longer than the start-stop at a traffic light
    static constexpr uint32_t MAX_GAP_MS = 3000;  // nothing is counted over a longer pause
    static constexpr uint32_t MAX_FUEL_GAP_MS = 15000;
    static constexpr uint32_t MIN_FINISHED_M = 500; // shorter ones do not go to the history

    static bool valid(const TripData &data);
    void restore(const TripData &data) { data_ = data; }
    // Runs in loop(). Returns true when data() should be stored.
    bool update(const TripInput &in);
    void reset(uint32_t clockSec);

    // The trip that has just ended, once.
    bool takeFinished(TripData &out);
    // Only the automatic one: the engine is stopped for STOPPED_MS, once for each stop. The trip can
    // still go on, so it may be given again, longer and with the same start.
    bool takeStopped(TripData &out);
    const TripData &data() const { return data_; }
    // Since the board started; a new trip does not change it.
    double travelledM() const { return travelledM_; }
    static float averageKmh(const TripData &data);
    float averageKmh() const { return averageKmh(data_); }
    // false: under 1 km measured. upperLimit: the real value is lower.
    static bool consumption(const TripData &data, float &litersPer100km, bool &upperLimit);
    bool consumption(float &litersPer100km, bool &upperLimit) const { return consumption(data_, litersPer100km, upperLimit); }

private:
    const bool automatic_;
    bool hasFinished_ = false;
    bool stopTold_ = false;
    uint32_t ranMs_ = 0;     // the last update() with the engine running, or the first one
    TripData finished_;
    TripData data_;
    double travelledM_ = 0;
    float restM_ = 0;        // under 1 m, not yet in data_
    uint32_t restMs_ = 0;    // under 1 s
    bool seen_ = false, running_ = false, checkNew_ = false;
    uint32_t atMs_ = 0, savedMs_ = 0;
    bool hasSpeed_ = false;
    float speed_ = 0;
    uint32_t speedAtMs_ = 0;
    bool hasFuel_ = false;
    float fuelGs_ = 0;
    bool full_ = false;
    uint32_t fuelAtMs_ = 0;
    double fuelFromM_ = 0;
};

// V13.5: the air flow and lambda are two requests, one after the other. They belong together only
// when read at most MAX_APART_MS apart: with the lambda of the round before, up to 30 s old, the
// readings hidden from it on the drives of 2026-12-16 were missed by a third more.
struct FuelReadings {
    bool known = false;     // both, and not expired
    float airGs = 0, lambda = 0;
    bool lambdaFull = false;
    uint32_t airAtMs = 0, lambdaAtMs = 0;
    bool fuelCut = false;   // now
};

class FuelPair {
public:
    static constexpr uint32_t MAX_APART_MS = 1500;
    // Writes the fuel fields of "in"; in.nowMs is already set. The last pair stays until the next one.
    void update(const FuelReadings &now, TripInput &in);

private:
    bool has_ = false;
    bool cut_ = false;      // when the newest air flow was read
    uint32_t airAtMs_ = 0;  // the newest air flow, also without its lambda
    bool seen_ = false;
    TripInput pair_;        // only the fuel fields
};

// V13: the trips that have ended, the newest first. Stored only when one is added.
struct TripHistoryData {
    static constexpr uint32_t SIZE = 8;
    uint32_t count = 0;
    uint32_t which[SIZE] = {}; // the number of the trip on the Trip page
    TripData trips[SIZE];
};

class TripHistory {
public:
    static constexpr uint32_t TRIPS = 3; // now, A, B
    static bool valid(const TripHistoryData &data);
    void restore(const TripHistoryData &data) { data_ = data; }
    void add(uint32_t which, const TripData &trip);
    bool clear(); // true when data() should be stored
    const TripHistoryData &data() const { return data_; }

private:
    TripHistoryData data_;
};

// V13: the consumption of this moment, from the same readings: l/100 km while driving, l/h
// while standing. A little smoothed, because the air flow changes with each breath of the engine.
class FuelNow {
public:
    static constexpr float MOST = 30.0f;           // l/100 km; more only when starting off
    static constexpr float DRIVING_KMH = 6.0f;     // from here l/100 km,
    static constexpr float STANDING_KMH = 3.0f;    // below this l/h
    static constexpr uint32_t MAX_AGE_MS = 12000;  // the air flow comes each 1 s or each 4 s

    void update(const TripInput &in);
    bool known() const { return known_; }
    bool perHour() const { return perHour_; }
    bool upperLimit() const { return full_; }
    float value() const;
    float gramsPerSecond() const { return gs_; }

private:
    bool known_ = false, perHour_ = true, full_ = false;
    float gs_ = 0, speed_ = 0;
    uint32_t airAtMs_ = 0;
};
