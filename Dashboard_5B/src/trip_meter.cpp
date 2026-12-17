#include "trip_meter.h"

#include <math.h>
#include <initializer_list>

namespace {
constexpr float AIR_FUEL_RATIO = 14.5f;       // diesel, by mass
constexpr float FUEL_G_PER_LITER = 835.0f;    // diesel at 15 C
constexpr float MIN_FUEL_DISTANCE_M = 1000.0f;
constexpr float LIMIT_SHARE = 0.1f;           // of the time, with lambda at the end of its scale
constexpr float MIN_LAMBDA = 0.5f;
constexpr float SMOOTH_MS = 1500.0f;

float fuelGs(const TripInput &in) { return in.fuelCut ? 0.0f : in.airGs / (AIR_FUEL_RATIO * in.lambda); }
} // namespace

bool TripMeter::valid(const TripData &data) {
    for (float value : {data.fuelG, data.fuelM, data.fuelS, data.limitS})
        if (!isfinite(value) || value < 0.0f) return false;
    return true;
}

void TripMeter::reset(uint32_t clockSec) {
    if (data_.distanceM >= MIN_FINISHED_M) {
        finished_ = data_;
        hasFinished_ = true;
    }
    data_ = TripData();
    data_.startSec = data_.lastSec = clockSec;
    restM_ = 0;
    restMs_ = 0;
    hasFuel_ = false;
    checkNew_ = false;
}

bool TripMeter::update(const TripInput &in) {
    const uint32_t step = in.nowMs - atMs_;
    const bool steady = seen_ && running_ && in.running && step <= MAX_GAP_MS;
    if (in.running && !running_) { // the engine has just started, or the board has
        checkNew_ = true;
        savedMs_ = in.nowMs;
    }
    const bool stopped = running_ && !in.running;
    if (in.running || !seen_) {
        ranMs_ = in.nowMs;
        stopTold_ = false;
    }
    seen_ = true;
    running_ = in.running;
    atMs_ = in.nowMs;

    bool restarted = false;
    // The clock is trusted only a few seconds after the board starts.
    if (checkNew_ && in.running && in.clockSec != 0) {
        checkNew_ = false;
        const bool old = automatic_ && data_.lastSec != 0 && in.clockSec > data_.lastSec && in.clockSec - data_.lastSec >= NEW_TRIP_S;
        if (old) {
            reset(in.clockSec);
            restarted = true;
        }
        if (data_.startSec == 0) data_.startSec = in.clockSec;
    }
    if (in.running && in.clockSec != 0) data_.lastSec = in.clockSec;

    if (steady) {
        restMs_ += step;
        data_.runningS += restMs_ / 1000;
        restMs_ %= 1000;
    }

    bool standing = false;
    if (!in.running || !in.hasSpeed) hasSpeed_ = false;
    else if (!hasSpeed_ || in.speedAtMs != speedAtMs_) {
        const float speed = in.speed > 0.0f ? in.speed + 0.5f : 0.0f;
        const uint32_t gap = in.speedAtMs - speedAtMs_;
        if (hasSpeed_ && gap <= MAX_GAP_MS) {
            const float metres = (speed + speed_) / 2.0f * static_cast<float>(gap) / 3600.0f;
            travelledM_ += metres;
            restM_ += metres;
            const uint32_t whole = static_cast<uint32_t>(restM_);
            data_.distanceM += whole;
            restM_ -= static_cast<float>(whole);
        }
        standing = hasSpeed_ && speed_ > 0.0f && speed <= 0.0f;
        hasSpeed_ = true;
        speed_ = speed;
        speedAtMs_ = in.speedAtMs;
    }

    if (!in.running || !in.hasFuel || !(in.lambda >= MIN_LAMBDA)) hasFuel_ = false;
    else if (!hasFuel_ || in.airAtMs != fuelAtMs_) {
        const float fuel = fuelGs(in);
        const bool full = in.lambdaFull && !in.fuelCut;
        const uint32_t gap = in.airAtMs - fuelAtMs_;
        if (hasFuel_ && gap <= MAX_FUEL_GAP_MS) {
            const float seconds = static_cast<float>(gap) / 1000.0f;
            data_.fuelG += (fuel + fuelGs_) / 2.0f * seconds;
            data_.fuelM += static_cast<float>(travelledM_ - fuelFromM_);
            data_.fuelS += seconds;
            if (full || full_) data_.limitS += seconds;
        }
        hasFuel_ = true;
        fuelGs_ = fuel;
        full_ = full;
        fuelAtMs_ = in.airAtMs;
        fuelFromM_ = travelledM_;
    }

    if (stopped) return true;
    if (restarted) { // stored at once: otherwise the old trip comes back and ends again at the next start
        savedMs_ = in.nowMs;
        return true;
    }
    if (!in.running || static_cast<uint32_t>(in.nowMs - savedMs_) < (standing ? SAVE_STANDING_MS : SAVE_MS)) return false;
    savedMs_ = in.nowMs;
    return true;
}

float TripMeter::averageKmh(const TripData &data) {
    return data.runningS == 0 ? 0.0f : static_cast<float>(data.distanceM) * 3.6f / static_cast<float>(data.runningS);
}

bool TripMeter::consumption(const TripData &data, float &litersPer100km, bool &upperLimit) {
    if (data.fuelM < MIN_FUEL_DISTANCE_M) return false;
    litersPer100km = data.fuelG / FUEL_G_PER_LITER / data.fuelM * 100000.0f;
    upperLimit = data.limitS > LIMIT_SHARE * data.fuelS;
    return true;
}

bool TripMeter::takeFinished(TripData &out) {
    if (!hasFinished_) return false;
    hasFinished_ = false;
    out = finished_;
    return true;
}

bool TripMeter::takeStopped(TripData &out) {
    if (!automatic_ || !seen_ || stopTold_ || atMs_ - ranMs_ < STOPPED_MS) return false;
    stopTold_ = true;
    if (data_.distanceM < MIN_FINISHED_M || data_.startSec == 0) return false; // without a start its row can not be found again
    out = data_;
    return true;
}

void FuelPair::update(const FuelReadings &now, TripInput &in) {
    if (!now.known) has_ = seen_ = false;
    else {
        if (!seen_ || now.airAtMs != airAtMs_) {
            seen_ = true;
            airAtMs_ = now.airAtMs;
            cut_ = now.fuelCut;
        }
        const int32_t apart = static_cast<int32_t>(now.lambdaAtMs - now.airAtMs);
        const bool together = (apart < 0 ? -static_cast<int64_t>(apart) : apart) <= MAX_APART_MS;
        if (together && (!has_ || pair_.airAtMs != now.airAtMs)) {
            has_ = true;
            pair_.airAtMs = now.airAtMs;
            pair_.airGs = now.airGs;
            pair_.lambda = now.lambda;
            pair_.lambdaFull = now.lambdaFull;
            pair_.fuelCut = cut_;
        }
    }
    in.hasFuel = has_ && in.nowMs - pair_.airAtMs <= TripMeter::MAX_FUEL_GAP_MS;
    in.airGs = pair_.airGs;
    in.lambda = pair_.lambda;
    in.lambdaFull = pair_.lambdaFull;
    in.fuelCut = pair_.fuelCut;
    in.airAtMs = pair_.airAtMs;
}

bool TripHistory::valid(const TripHistoryData &data) {
    if (data.count > TripHistoryData::SIZE) return false;
    for (uint32_t i = 0; i < data.count; ++i)
        if (data.which[i] >= TRIPS || !TripMeter::valid(data.trips[i])) return false;
    return true;
}

void TripHistory::add(uint32_t which, const TripData &trip) {
    // The same trip again, longer: it went on after a stop. Its old row goes, else the oldest one.
    uint32_t old = 0;
    while (old < data_.count && !(trip.startSec != 0 && data_.which[old] == which && data_.trips[old].startSec == trip.startSec)) ++old;
    if (old == data_.count && data_.count < TripHistoryData::SIZE) ++data_.count;
    for (uint32_t i = old < data_.count ? old : data_.count - 1; i > 0; --i) {
        data_.which[i] = data_.which[i - 1];
        data_.trips[i] = data_.trips[i - 1];
    }
    data_.which[0] = which;
    data_.trips[0] = trip;
}

bool TripHistory::clear() {
    if (data_.count == 0) return false;
    data_ = TripHistoryData();
    return true;
}

void FuelNow::update(const TripInput &in) {
    const bool usable = in.running && in.hasSpeed && in.hasFuel && in.lambda >= MIN_LAMBDA &&
                        static_cast<uint32_t>(in.nowMs - in.airAtMs) <= MAX_AGE_MS;
    if (!usable) {
        known_ = false;
        return;
    }
    if (in.speed >= DRIVING_KMH) perHour_ = false;
    else if (in.speed < STANDING_KMH) perHour_ = true;
    speed_ = in.speed > 0.0f ? in.speed + 0.5f : 0.0f;
    full_ = in.lambdaFull && !in.fuelCut;
    if (in.fuelCut) gs_ = 0.0f;
    else if (!known_ || gs_ <= 0.0f) gs_ = fuelGs(in);
    else if (in.airAtMs != airAtMs_) {
        const float gap = static_cast<float>(in.airAtMs - airAtMs_);
        gs_ += (fuelGs(in) - gs_) * gap / (gap + SMOOTH_MS);
    }
    airAtMs_ = in.airAtMs;
    known_ = true;
}

float FuelNow::value() const {
    const float perHour = gs_ * 3600.0f / FUEL_G_PER_LITER;
    if (perHour_ || speed_ <= 0.0f) return perHour;
    const float per100 = perHour * 100.0f / speed_;
    return per100 < MOST ? per100 : MOST;
}
