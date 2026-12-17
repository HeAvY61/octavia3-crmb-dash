// PC test: g++ -std=c++17 -Wall -Wextra tests/test_trip_meter.cpp src/trip_meter.cpp -o test_trip
#include "../src/trip_meter.h"
#include <cmath>
#include <cstdio>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)
static bool near(double a, double b, double e) { return std::fabs(a - b) <= e; }

struct Bench {
    TripMeter trip; TripInput in; int saves = 0;
    Bench() { in.nowMs = 0xFFFF0000u; in.clockSec = 800000000; } // millis() wraps during the tests
    // A new speed each 200 ms and a new air flow each 4 s; update() every 10 ms, as in loop().
    void run(uint32_t seconds, float kmh, bool running = true, float air = 0, float lambda = 0) {
        for (uint32_t t = 0; t < seconds * 1000; t += 10) {
            in.nowMs += 10; if (in.clockSec && in.nowMs % 1000 < 10) ++in.clockSec;
            in.running = running; in.hasSpeed = running; in.speed = kmh;
            if (running && in.nowMs % 200 < 10) in.speedAtMs = in.nowMs;
            in.hasFuel = air > 0; in.airGs = air; in.lambda = lambda;
            if (in.hasFuel && in.nowMs % 4000 < 10) in.airAtMs = in.nowMs;
            saves += trip.update(in);
        }
    }
};
// The ECU gives whole km/h, rounded down: on 2026-12-15 the sum was 7.93 km and the ECU
// counter 8.18 km. Half a km/h more while moving gives 8.16 km.
static void distance_time_and_average() {
    Bench b; b.run(3600, 59.0f); // 59.5 km/h
    CHECK(near(b.trip.data().distanceM, 59500, 60)); CHECK(near(b.trip.data().runningS, 3600, 2));
    CHECK(near(b.trip.averageKmh(), 59.5, 0.1)); CHECK(near(b.trip.travelledM(), 59500, 60));
    b.run(1800, 0); CHECK(near(b.trip.data().distanceM, 59500, 60)); CHECK(near(b.trip.data().runningS, 5400, 3)); // standing: time only
    Bench e; CHECK(e.trip.averageKmh() == 0);
}
static void pauses_are_not_invented() {
    Bench b; b.run(60, 99.5f); const uint32_t m = b.trip.data().distanceM, s = b.trip.data().runningS;
    b.in.nowMs += 600000; b.run(1, 99.5f);                         // loop() stopped for 10 minutes
    CHECK(b.trip.data().distanceM - m < 60 && b.trip.data().runningS - s <= 2);
    b.in.hasSpeed = false; for (int i = 0; i < 500; ++i) { b.in.nowMs += 10; b.trip.update(b.in); } // 5 s without speed
    const uint32_t k = b.trip.data().distanceM; b.run(1, 99.5f); CHECK(b.trip.data().distanceM - k < 60);
}
static void saved_when_the_engine_stops_and_every_few_minutes() {
    Bench b; b.run(60, 50); CHECK(b.saves == 0); b.run(10, 0, false); CHECK(b.saves == 1);
    b.run(60, 0, false); CHECK(b.saves == 1);
    b.run(TripMeter::SAVE_MS / 1000 * 2 + 5, 50); CHECK(b.saves == 3);
}
// The board may lose power together with the ignition, and before that the car always stands.
static void saved_when_the_car_stops() {
    Bench b; b.run(100, 50); CHECK(b.saves == 0); b.run(1, 0); CHECK(b.saves == 1); b.run(20, 0); CHECK(b.saves == 1);
    b.run(10, 50); b.run(5, 0); CHECK(b.saves == 1);                    // in a queue: not each time
    b.run(40, 50); b.run(5, 0); CHECK(b.saves == 2);
}
static void a_new_trip_after_two_hours() {
    Bench b; b.run(600, 59.5f); b.run(10, 0, false); const TripData saved = b.trip.data();
    Bench c; c.trip.restore(saved); c.in.clockSec = saved.lastSec + 7100; c.run(60, 59.5f);
    CHECK(near(c.trip.data().distanceM, saved.distanceM + 1000, 25));
    Bench d; d.trip.restore(saved); d.in.clockSec = 0; d.run(5, 59.5f);  // clock not trusted yet
    CHECK(d.trip.data().distanceM >= saved.distanceM);
    d.in.clockSec = saved.lastSec + 7300; d.run(60, 59.5f); CHECK(near(d.trip.data().distanceM, 1000, 100));
    CHECK(d.trip.data().startSec > saved.lastSec);
    Bench e; e.trip.restore(saved); e.in.clockSec = 0; e.run(60, 59.5f); CHECK(e.trip.data().distanceM > saved.distanceM); // never: continues
    // the board stayed on: the same rule
    b.run(7300, 0, false); b.run(60, 59.5f); CHECK(near(b.trip.data().distanceM, 1000, 50));
    Bench f; f.trip.restore(saved); f.in.clockSec = saved.lastSec - 900000; f.run(60, 59.5f); CHECK(f.trip.data().distanceM > saved.distanceM); // clock set back
}
static void reset_by_the_user() {
    Bench b; b.run(600, 59.5f, true, 10, 2); const double total = b.trip.travelledM(); b.trip.reset(b.in.clockSec);
    CHECK(b.trip.data().distanceM == 0 && b.trip.data().runningS == 0 && b.trip.data().startSec == b.in.clockSec); CHECK(b.trip.travelledM() == total);
    float l; bool most; CHECK(!b.trip.consumption(l, most));
    b.run(60, 59.5f); CHECK(near(b.trip.data().distanceM, 1000, 25));
}
static void estimated_consumption() {
    float l = 0; bool most = true;
    Bench b; b.run(55, 59.5f, true, 14.5f, 1); CHECK(!b.trip.consumption(l, most)); // under 1 km
    b.run(3600, 59.5f, true, 14.5f, 1); CHECK(b.trip.consumption(l, most) && !most); // 1 g/s = 3600 g/h = 4.31 l at 60 km/h
    CHECK(near(l, 3600 / 835.0 / 60 * 100, 0.05));
    Bench c; c.run(1800, 59.5f, true, 14.5f, 1); c.in.fuelCut = true; c.run(1800, 59.5f, true, 14.5f, 1); CHECK(c.trip.consumption(l, most)); CHECK(near(l, 3.59, 0.05));
    Bench d; d.run(1800, 59.5f, true, 14.5f, 1); d.in.lambdaFull = true; d.run(400, 59.5f, true, 14.5f, 2); CHECK(d.trip.consumption(l, most) && most);
    Bench e; e.run(1800, 59.5f, true, 14.5f, 0); CHECK(!e.trip.consumption(l, most)); // impossible lambda
    Bench f; f.run(600, 59.5f, true, 14.5f, 1); f.run(3000, 99.5f); CHECK(f.trip.consumption(l, most)); CHECK(near(l, 7.185, 0.1)); // only where it was measured
}
static void bad_data_is_not_restored() {
    TripData d; d.distanceM = 5; d.fuelG = NAN; CHECK(!TripMeter::valid(d)); d.fuelG = -1; CHECK(!TripMeter::valid(d)); d.fuelG = 3; CHECK(TripMeter::valid(d));
}
// V13: trips A and B, reset only by the user
static void only_the_automatic_trip_restarts() {
    TripMeter a(false); TripInput in; in.running = true; in.hasSpeed = true; in.speed = 59.5f; in.clockSec = 1000;
    const auto run = [&](uint32_t seconds) { for (uint32_t i = 0; i < seconds * 10; ++i) { in.nowMs += 100; if (i % 10 == 0) ++in.clockSec; in.speedAtMs = in.nowMs; a.update(in); } };
    run(600); const uint32_t m = a.data().distanceM, start = a.data().startSec; CHECK(m > 9000); in.running = false; run(10); in.clockSec += 9000; in.running = true; run(60);
    CHECK(a.data().distanceM > m + 900); CHECK(a.data().startSec == start); TripData out; CHECK(!a.takeFinished(out));
    a.reset(in.clockSec); CHECK(a.data().distanceM == 0); CHECK(a.takeFinished(out) && out.distanceM > m); CHECK(!a.takeFinished(out));
}
static void finished_trips_are_given_once() {
    Bench b; TripData out; b.run(600, 59.5f); CHECK(!b.trip.takeFinished(out)); const TripData saved = b.trip.data();
    b.run(7300, 0, false); b.run(5, 59.5f); CHECK(b.trip.takeFinished(out)); CHECK(near(out.distanceM, saved.distanceM, 20) && out.startSec == saved.startSec);
    CHECK(!b.trip.takeFinished(out)); b.trip.reset(b.in.clockSec); CHECK(!b.trip.takeFinished(out)); // only some metres: not a trip
}
// V13.5: the power goes with the key, so what is not stored at once comes back at the next start.
// store() keeps the order of update_trips() in journey.h: first the history, then the trip.
static void short_starts_do_not_repeat_the_trip() {
    Bench first; first.run(600, 59.5f); first.run(10, 0, false);
    TripData flash = first.trip.data(); uint32_t clock = flash.lastSec; static TripHistory history; uint8_t given = 0;
    for (uint8_t start = 0; start < 4; ++start) {
        Bench b; b.trip.restore(flash); clock += 9000; b.in.clockSec = clock;
        for (uint32_t s = 0; s < 120; ++s) {
            const int before = b.saves; b.run(1, 0); TripData ended;
            if (b.trip.takeFinished(ended)) { history.add(0, ended); ++given; }
            if (b.saves != before) flash = b.trip.data();
        }
        clock = b.in.clockSec;
    }
    CHECK(given == 1); CHECK(history.data().count == 1);
}
// V13.6: the trip that counts is in the history as soon as the car stands, not at the next start.
static void a_stopped_trip_is_given_once() {
    const uint32_t wait = TripMeter::STOPPED_MS / 1000; TripData out;
    Bench b; b.run(600, 59.5f); b.run(wait - 5, 0, false); CHECK(!b.trip.takeStopped(out)); // start-stop at a traffic light
    b.run(10, 0, false); CHECK(b.trip.takeStopped(out) && out.distanceM == b.trip.data().distanceM && out.startSec == b.trip.data().startSec);
    b.run(600, 0, false); CHECK(!b.trip.takeStopped(out)); TripData ended; CHECK(!b.trip.takeFinished(ended)); CHECK(b.trip.data().distanceM == out.distanceM); // it can still go on
    const uint32_t first = out.distanceM; b.run(600, 59.5f); CHECK(!b.trip.takeStopped(out)); b.run(wait + 5, 0, false);
    CHECK(b.trip.takeStopped(out) && out.distanceM > first + 9000 && out.startSec == b.trip.data().startSec);
    Bench power; power.trip.restore(out); power.run(wait + 5, 0, false); TripData again; CHECK(power.trip.takeStopped(again) && again.startSec == out.startSec); // the power went with the key
    Bench small; small.run(20, 59.5f); small.run(wait + 5, 0, false); CHECK(!small.trip.takeStopped(out)); // under 0.5 km
    Bench noClock; noClock.in.clockSec = 0; noClock.run(600, 59.5f); noClock.run(wait + 5, 0, false); CHECK(!noClock.trip.takeStopped(out)); // it could not be found again in the history
    Bench manual; TripMeter a(false); a.restore(b.trip.data()); for (uint32_t t = 0; t < 200000; t += 10) { manual.in.nowMs += 10; a.update(manual.in); } CHECK(!a.takeStopped(out)); // A and B go on until their reset
}
// The same trip goes on: its row grows and is the newest again, also with others after it.
static void a_trip_that_goes_on_keeps_its_row() {
    static TripHistory h; TripData now, a; now.startSec = 5; now.distanceM = 1000; a.startSec = 2; a.distanceM = 9000; h.add(0, now); h.add(1, a);
    now.distanceM = 3000; h.add(0, now); CHECK(h.data().count == 2); CHECK(h.data().which[0] == 0 && h.data().trips[0].distanceM == 3000); CHECK(h.data().which[1] == 1 && h.data().trips[1].distanceM == 9000);
}
// The power goes between the two writes: the trip ends again and must not be there twice.
static void the_same_trip_is_kept_once() {
    static TripHistory h; TripData d; d.startSec = 5; d.distanceM = 1000; h.add(0, d); d.distanceM = 1200; h.add(0, d);
    CHECK(h.data().count == 1 && h.data().trips[0].distanceM == 1200); h.add(1, d); CHECK(h.data().count == 2);
    d.startSec = 0; h.add(0, d); h.add(0, d); CHECK(h.data().count == 4); // without a date they can not be compared
}
static void history_keeps_the_newest() {
    static TripHistory h; TripData d; d.distanceM = 1000; CHECK(h.data().count == 0);
    for (uint32_t i = 1; i <= TripHistoryData::SIZE + 3; ++i) { d.startSec = i; h.add(i % 2, d); }
    CHECK(h.data().count == TripHistoryData::SIZE); CHECK(h.data().trips[0].startSec == TripHistoryData::SIZE + 3); CHECK(h.data().which[0] == (TripHistoryData::SIZE + 3) % 2);
    CHECK(h.data().trips[TripHistoryData::SIZE - 1].startSec == 4); CHECK(TripHistory::valid(h.data()));
    TripHistoryData bad = h.data(); bad.count = TripHistoryData::SIZE + 1; CHECK(!TripHistory::valid(bad)); bad = h.data(); bad.trips[2].fuelG = NAN; CHECK(!TripHistory::valid(bad));
    bad = h.data(); bad.which[1] = 9; CHECK(!TripHistory::valid(bad)); TripHistory k; k.restore(h.data()); CHECK(k.data().trips[0].startSec == h.data().trips[0].startSec);
}
// V13.2: emptied from the Card page; the trips that are still counted are in TripMeter, not here.
static void history_emptied_by_the_user() {
    static TripHistory h; CHECK(!h.clear()); TripData d; d.distanceM = 1000; d.startSec = 5; h.add(2, d); h.add(0, d);
    CHECK(h.clear()); CHECK(h.data().count == 0 && TripHistory::valid(h.data()) && h.data().trips[0].distanceM == 0); CHECK(!h.clear());
    d.startSec = 9; h.add(1, d); CHECK(h.data().count == 1 && h.data().trips[0].startSec == 9 && h.data().which[0] == 1);
}
static void consumption_now() {
    FuelNow f; TripInput in; in.running = true; in.hasSpeed = true; in.hasFuel = true; in.airGs = 14.5f; in.lambda = 1; in.speed = 59.5f; // 1 g/s
    const auto run = [&](int seconds) { for (int i = 0; i < seconds * 10; ++i) { in.nowMs += 100; if (i % 10 == 0) in.airAtMs = in.nowMs; in.speedAtMs = in.nowMs; f.update(in); } };
    CHECK(!f.known()); run(10); CHECK(f.known() && !f.perHour() && !f.upperLimit()); CHECK(near(f.value(), 7.185, 0.05));       // 4.31 l/h at 60 km/h
    in.airGs = 29; run(2); CHECK(f.value() > 10 && f.value() < 14.4); run(8); CHECK(near(f.value(), 14.37, 0.1));            // smooth, but in seconds
    in.fuelCut = true; run(1); CHECK(f.value() == 0); in.fuelCut = false;                                                   // no injection: at once
    in.airGs = 4; in.lambda = 2; in.speed = 0; run(10); CHECK(f.perHour()); CHECK(near(f.value(), 4 / 29.0 * 3600 / 835, 0.02));
    in.speed = 8; run(2); CHECK(!f.perHour()); in.speed = 4; run(2); CHECK(!f.perHour()); in.speed = 2; run(2); CHECK(f.perHour()); // no flicker between the units
    in.speed = 10; in.airGs = 100; in.lambda = 1; run(10); CHECK(f.value() == FuelNow::MOST);                                 // the display stops here
    in.lambdaFull = true; run(1); CHECK(f.upperLimit()); in.lambdaFull = false;
    for (int i = 0; i < 200; ++i) { in.nowMs += 100; in.speedAtMs = in.nowMs; f.update(in); } CHECK(!f.known());             // air flow is old
    run(2); CHECK(f.known()); in.hasFuel = false; run(1); CHECK(!f.known()); in.hasFuel = true; run(1); in.hasSpeed = false; run(1); CHECK(!f.known()); in.hasSpeed = true; in.running = false; run(1); CHECK(!f.known());
}
// V13.5: air flow and lambda are two requests. Only neighbours belong together.
static void air_and_lambda_are_used_in_pairs() {
    FuelPair p; TripInput in; FuelReadings r; const uint32_t T = 0xFFFFE000u; // millis() wraps
    const auto at = [&](uint32_t ms) { in.nowMs = T + ms; p.update(r, in); };
    r.known = true; r.airGs = 20; r.airAtMs = T; r.lambda = 2; r.lambdaAtMs = T - 3000; at(10); CHECK(!in.hasFuel);      // lambda of the round before
    r.lambda = 1.5f; r.lambdaAtMs = T + 1000; at(1010); CHECK(in.hasFuel && in.airGs == 20 && in.lambda == 1.5f && in.airAtMs == T);
    r.airGs = 60; r.airAtMs = T + 4000; at(4010); CHECK(in.hasFuel && in.airGs == 20 && in.lambda == 1.5f && in.airAtMs == T); // waits for its lambda
    r.lambda = 1.2f; r.lambdaAtMs = T + 5000; at(5010); CHECK(in.airGs == 60 && in.lambda == 1.2f && in.airAtMs == T + 4000);
    r.lambda = 1.9f; r.lambdaAtMs = T + 5400; at(5410); CHECK(in.lambda == 1.2f);                                             // one pair for each air flow
    r.airGs = 30; r.airAtMs = T + 6000; at(6010); CHECK(in.airGs == 30 && in.lambda == 1.9f);                                // the lambda may come first
    at(6000 + TripMeter::MAX_FUEL_GAP_MS); CHECK(in.hasFuel); at(6001 + TripMeter::MAX_FUEL_GAP_MS); CHECK(!in.hasFuel);
    r.airAtMs = r.lambdaAtMs = in.nowMs; at(22000); CHECK(in.hasFuel); r.known = false; at(22050); CHECK(!in.hasFuel); r.known = true; at(22100); CHECK(in.hasFuel);
}
// With the accelerator released at the moment of the air flow no fuel was burnt then, also if the lambda comes after it is pressed again.
static void the_fuel_cut_belongs_to_the_air_flow() {
    FuelPair p; TripInput in; FuelReadings r; r.known = true; r.airGs = 20; r.lambda = 2; r.airAtMs = 1000; r.lambdaAtMs = 0;
    r.lambdaAtMs = 1u - 4000u; r.fuelCut = true; in.nowMs = 1000; p.update(r, in); CHECK(!in.hasFuel);
    r.fuelCut = false; r.lambdaAtMs = 2000; in.nowMs = 2000; p.update(r, in); CHECK(in.hasFuel && in.fuelCut);
    r.airAtMs = 5000; r.lambdaAtMs = 6000; in.nowMs = 5000; p.update(r, in); in.nowMs = 6000; p.update(r, in); CHECK(in.hasFuel && !in.fuelCut);
}
int main() {
    air_and_lambda_are_used_in_pairs(); the_fuel_cut_belongs_to_the_air_flow();
    distance_time_and_average(); pauses_are_not_invented(); saved_when_the_engine_stops_and_every_few_minutes(); saved_when_the_car_stops(); a_new_trip_after_two_hours();
    reset_by_the_user(); estimated_consumption(); bad_data_is_not_restored();
    only_the_automatic_trip_restarts(); finished_trips_are_given_once(); short_starts_do_not_repeat_the_trip(); a_stopped_trip_is_given_once(); a_trip_that_goes_on_keeps_its_row(); the_same_trip_is_kept_once(); history_keeps_the_newest(); history_emptied_by_the_user(); consumption_now();
    printf("trip_meter: %d checks, %d failures\n", checks, failures); return failures != 0;
}
