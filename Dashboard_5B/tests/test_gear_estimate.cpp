// PC tests: g++ -std=c++17 -Wall -Wextra tests/test_gear_estimate.cpp src/gear_estimate.cpp src/obd/*.cpp -o test_gear
// The tests/ folder is not compiled by Arduino. The simulated drives go through the real OBD client,
// so engine and road speed have its delays and rounding. The car is simulated, not measured.
#include "../src/gear_estimate.h"
#include "../src/obd_client.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

static int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); } } while (0)

static GearSample at(float value, uint32_t ms) { GearSample s; s.valid = true; s.value = value; s.atMs = ms; return s; }

// Engine speed every 100 ms, road speed every 200 ms. Returns the moment of the first change, or 0.
static uint32_t feed(GearEstimator &g, uint32_t from, uint32_t to, float rpm, float speed) {
    const uint8_t start = g.gear(); uint32_t changed = 0;
    for (uint32_t t = from; t < to; t += 10) {
        g.update(at(rpm, t - t % 100), at(speed, t - (t + 150) % 200), t);
        if (changed == 0 && g.gear() != start) changed = t;
    }
    return changed;
}

static void constants() {
    const float expected[] = {110.9f, 57.6f, 37.1f, 25.6f, 20.2f, 16.9f};
    for (int i = 0; i < 6; ++i) CHECK(std::fabs(GEAR_RPM_PER_KMH[i] - expected[i]) < 0.1f);
}
static void every_gear_is_found_and_needs_time() {
    const float speeds[] = {15, 30, 50, 70, 90, 120};
    for (uint32_t start : {1000u, 0xFFFFF000u}) for (int i = 0; i < 6; ++i) {
        GearEstimator g;
        const uint32_t from = start - start % 200;
        uint32_t changed = 0;
        for (uint32_t k = 0; k < 2000; k += 10) {
            const uint32_t t = from + k;
            g.update(at(GEAR_RPM_PER_KMH[i] * speeds[i], from + k / 100 * 100), at(speeds[i], from + (k + 150) / 200 * 200 - 150), t);
            if (changed == 0 && g.gear() != 0) changed = k;
        }
        CHECK(g.gear() == i + 1); CHECK(changed >= 600 && changed <= 1000);
        CHECK(std::fabs(g.measured() - GEAR_RPM_PER_KMH[i]) < 0.01f);
    }
}
// V13.7: rpm per km/h, as measured for each gear on the drive of 2026-12-17 (median; speed + 0.25 km/h).
static void the_automatic_gearbox_of_the_drive() {
    const float measured[7] = {139.4f, 86.98f, 55.66f, 38.56f, 28.63f, 22.86f, 19.20f}, speeds[7] = {10, 20, 35, 50, 65, 80, 89};
    for (int i = 0; i < 7; ++i) {
        CHECK(std::fabs(measured[i] / AUTOMATIC_RPM_PER_KMH[i] - 1) < (i == 0 ? 0.04f : 0.01f));
        GearEstimator g; g.setAutomatic(true); feed(g, 1000, 4000, measured[i] * (speeds[i] + 0.25f), speeds[i]); CHECK(g.gear() == i + 1);
        g.reset(); CHECK(g.automatic() && g.gear() == 0);
    }
    GearEstimator g; feed(g, 1000, 4000, 19.2f * 89.25f, 89); CHECK(g.gear() != 7); // the table of the manual one: what the board showed that day
    g.setAutomatic(true); CHECK(g.gear() == 0); feed(g, 4000, 7000, 19.2f * 89.25f, 89); CHECK(g.gear() == 7);
    g.setAutomatic(true); CHECK(g.gear() == 7); g.setAutomatic(false); CHECK(g.gear() == 0);
}
static void no_match_means_no_gear() {
    GearEstimator g;
    feed(g, 1000, 6000, 2500, 77); CHECK(g.gear() == 0); CHECK(g.measured() > 32 && g.measured() < 33); // between III and IV
    g.reset(); feed(g, 1000, 6000, 800, 0); CHECK(g.gear() == 0 && g.measured() == 0);
    g.reset(); feed(g, 1000, 6000, 111 * 7, 7); CHECK(g.gear() == 0);      // below 8 km/h
    g.reset(); feed(g, 1000, 6000, 800, 90); CHECK(g.gear() == 0);         // coasting
    g.reset(); feed(g, 1000, 6000, 0, 50); CHECK(g.gear() == 0);           // engine off while moving
}
static void clutch_stop_and_lost_data_clear_the_gear() {
    GearEstimator g;
    feed(g, 1000, 4000, 2560, 100 / 1.0f * 1.0f); CHECK(g.gear() == 4);
    uint32_t gone = feed(g, 4000, 6000, 1200, 100); CHECK(g.gear() == 0 && gone >= 4200 && gone <= 4900);
    feed(g, 6000, 9000, 2560, 100); CHECK(g.gear() == 4);
    feed(g, 9000, 9200, 4000, 100); feed(g, 9200, 10000, 2560, 100); CHECK(g.gear() == 4); // one bad reading does not clear it
    gone = feed(g, 10000, 10400, 2560, 5); CHECK(g.gear() == 0 && gone < 10300);           // almost stopped: immediately
    feed(g, 11000, 14000, 2560, 100); CHECK(g.gear() == 4);
    GearSample missing; g.update(missing, at(100, 14000), 14000); CHECK(g.gear() == 0 && g.measured() == 0);
    feed(g, 15000, 18000, 2560, 100); CHECK(g.gear() == 4);
    for (uint32_t t = 18000; t < 20000; t += 10) g.update(at(2560, 17900), at(100, 17850), t); // the values no longer change
    CHECK(g.gear() == 0 && g.measured() == 0);
}
static void acceleration_between_samples_is_corrected() {
    // First gear, 3000 rpm/s: without interpolation the ratio would be wrong by up to 10%.
    GearEstimator g; float worst = 0;
    for (uint32_t t = 0; t < 1500; ++t) {
        const uint32_t r = t - t % 100, s = t < 50 ? 0 : t - (t + 150) % 200;
        const auto rpm = [](uint32_t x) { return 1500.0f + 2.5f * x; };
        g.update(at(rpm(r), r), at(rpm(s) / GEAR_RPM_PER_KMH[0], s), t);
        if (g.measured() > 0) worst = std::max(worst, std::fabs(g.measured() / GEAR_RPM_PER_KMH[0] - 1));
    }
    CHECK(worst < 0.005f); CHECK(g.gear() == 1);
}
static void slow_roll_at_idle_is_not_a_gear() {
    // Neutral, 800 rpm, from 25 down to 8 km/h: passes through the ratios of gears II and I.
    GearEstimator g; bool any = false;
    for (uint32_t t = 0; t < 12000; t += 10) {
        const float v = 25.0f - 17.0f * t / 12000.0f;
        g.update(at(800, t - t % 100), at(std::floor(v), t < 50 ? 0 : t - (t + 150) % 200), t); any |= g.gear() != 0;
    }
    CHECK(!any);
}

// ------------------------------------------------------------ Simulated drives
struct Car {
    double speed = 0, rpm = 820; int gear = 0; // 0 = clutch pressed or neutral
};
struct Setup { double scale = 1; bool awd = false; uint32_t latency = 10, loop = 10; bool rounds = false; };
struct Result {
    double engaged = 0, right = 0, wrong = 0, open = 0, stale = 0; // seconds
    std::vector<double> delays; int changes = 0, seen = 0;
};
static std::vector<std::pair<uint32_t, std::vector<uint8_t>>> replies;
static uint32_t clockMs, latencyMs; static Car car; static bool roundSpeed;
static bool send(uint32_t id, const uint8_t *d, uint8_t) {
    if (id != 0x7DF) return true;
    const uint8_t pid = d[2]; std::vector<uint8_t> r;
    if (pid % 0x20 == 0) r = {6, 0x41, pid, 0xFF, 0xFF, 0xFF, 0xFF};
    else if (pid == 0x0C) { const int raw = static_cast<int>(car.rpm * 4); r = {4, 0x41, pid, static_cast<uint8_t>(raw >> 8), static_cast<uint8_t>(raw)}; }
    else if (pid == 0x0D) r = {3, 0x41, pid, static_cast<uint8_t>(car.speed + (roundSpeed ? 0.5 : 0))};
    else r = {6, 0x41, pid, 1, 1, 1, 1};
    r.resize(8); replies.push_back({clockMs + latencyMs, r}); return true;
}
static const double AWD = 3.875 / 3.450;
static void drive(const Setup &setup, unsigned seed, Result &out) {
    std::mt19937 random(seed);
    const auto between = [&](double a, double b) { return a + (b - a) * (random() % 10001) / 10000.0; };
    ObdClient client; GearEstimator estimator; client.begin(send, 0); replies.clear(); car = Car();
    latencyMs = setup.latency; roundSpeed = setup.rounds; clockMs = 0;
    uint32_t nextLoop = 0, engagedAt = 0, leftAt = 0; int lastGear = 0; bool announced = false;
    const double scale = setup.scale * (setup.awd ? AWD : 1);
    const auto step = [&](double speedChange, int gear, double freeRpm, double rpmRate) { // 1 ms
        car.speed = std::max(0.0, car.speed + speedChange / 1000);
        if (gear > 0) {
            const double linked = car.speed * GEAR_RPM_PER_KMH[gear - 1] * scale;
            car.rpm = std::max(linked, gear == 1 ? 820.0 : 0.0);
        } else {
            const double move = rpmRate / 1000; car.rpm += std::max(-move, std::min(move, freeRpm - car.rpm));
        }
        if (gear != car.gear) {
            if (car.gear != 0) { lastGear = car.gear; leftAt = clockMs; }
            car.gear = gear; engagedAt = clockMs; announced = false; if (gear != 0) ++out.changes;
        }
        ++clockMs;
        for (size_t i = 0; i < replies.size();) {
            if (replies[i].first > clockMs || nextLoop > clockMs) { ++i; continue; }
            const auto f = replies[i].second; replies.erase(replies.begin() + static_cast<std::ptrdiff_t>(i));
            client.onFrame(0x7E8, false, f.data(), 8, clockMs);
        }
        if (nextLoop <= clockMs) {
            client.poll(clockMs); nextLoop = clockMs + 1 + random() % setup.loop;
            GearSample r, s;
            r.valid = client.sample(ObdSignal::Rpm, clockMs, r.value, r.atMs);
            s.valid = client.sample(ObdSignal::Speed, clockMs, s.value, s.atMs);
            estimator.update(r, s, clockMs);
        }
        const int shown = estimator.gear();
        const bool linked = car.gear != 0 && car.speed >= 9;
        if (linked) out.engaged += 0.001; else out.open += 0.001;
        if (shown != 0) {
            if (shown == car.gear) out.right += 0.001;
            else if (shown == lastGear && clockMs - leftAt < 1500) out.stale += 0.001; // the gear just left
            else out.wrong += 0.001;
        }
        if (linked && !announced && shown == car.gear) { announced = true; ++out.seen; out.delays.push_back((clockMs - engagedAt) / 1000.0); }
    };
    const auto run = [&](double seconds, double acceleration, int gear, double freeRpm = 820, double rate = 2500) {
        for (int i = 0; i < seconds * 1000; ++i) step(acceleration, gear, freeRpm, rate);
    };
    run(3, 0, 0);
    for (int trip = 0; trip < 6; ++trip) {
        const double up[] = {0, between(1900, 3800), between(1900, 3600), between(1800, 3300), between(1800, 3000), between(1800, 2800)};
        const double pull[] = {0, between(5, 11), between(4, 8), between(3, 6), between(2, 4), between(1, 3), between(0.5, 2)};
        const int top = 2 + static_cast<int>(random() % 5);
        for (int gear = 1; gear <= top; ++gear) {
            // Clutch: the engine speed falls towards that of the next gear or rises a little before.
            run(between(0.3, 1.2), -1, 0, car.speed * GEAR_RPM_PER_KMH[gear - 1] * scale, between(1500, 4000));
            if (gear < top) while (car.rpm < up[gear] || car.gear != gear) step(pull[gear], gear, 0, 0);
            else run(between(5, 25), between(-0.4, 0.4), gear);
        }
        if (random() % 2) { run(between(0.3, 1), 0, 0, 3000, 5000); run(between(2, 8), 0.2, top); } // clutch touched, with engine speed up
        if (random() % 2) run(between(3, 12), -2, 0);                                                // coasting
        for (int gear = top - 1; gear >= 2; --gear) {                                                 // braking with downshifts
            while (car.speed * GEAR_RPM_PER_KMH[gear - 1] * scale > between(1500, 2300) && car.speed > 12) step(-between(3, 9), gear + 1 <= top && car.speed * GEAR_RPM_PER_KMH[gear] * scale > 900 ? gear + 1 : 0, 820, 2500);
            run(between(0.3, 1.0), -2, 0, car.speed * GEAR_RPM_PER_KMH[gear - 1] * scale, 3500);
            run(between(0.5, 3), -3, gear);
        }
        while (car.speed > 0) step(-between(3, 8), 0, 820, 2500);
        run(between(2, 6), 0, 0);
    }
}
static Result many(const Setup &setup, int trips = 40) {
    Result r; for (int i = 1; i <= trips; ++i) drive(setup, static_cast<unsigned>(i), r);
    std::sort(r.delays.begin(), r.delays.end());
    const double shown = r.right + r.wrong + r.stale;
    printf("  scale %+3.0f%%%s ECU %2u ms loop <=%3u ms%s: engaged %5.0f s, correct %4.1f%%, wrong gear %5.2f%% of the displayed time (%.1f s), old %.1f%%, "
           "seen %d/%d, delay %.2f median %.2f p95 s\n", (setup.scale - 1) * 100, setup.awd ? " 4x4" : "    ", static_cast<unsigned>(setup.latency),
           static_cast<unsigned>(setup.loop), setup.rounds ? " rounded" : "", r.engaged, 100 * r.right / r.engaged, 100 * r.wrong / std::max(0.001, shown), r.wrong,
           100 * r.stale / std::max(0.001, shown), r.seen, r.changes, r.delays.empty() ? 0 : r.delays[r.delays.size() / 2],
           r.delays.empty() ? 0 : r.delays[r.delays.size() * 95 / 100]);
    return r;
}
static void simulated_drives() {
    for (uint32_t loop : {10u, 130u}) for (int percent : {-5, -3, 0, 3, 5}) {
        Setup s; s.scale = 1 + percent / 100.0; s.loop = loop; s.latency = loop == 10 ? 10 : 30;
        const Result r = many(s);
        CHECK(r.wrong < 0.005 * r.right);
        if (percent >= -3 && percent <= 3) CHECK(r.right > 0.6 * r.engaged);
    }
    Setup s; s.rounds = true; CHECK(many(s).wrong < 0.005 * many(s).right);
    s = Setup(); s.awd = true; many(s); // known wrong case, only reported
}

int main() {
    constants(); every_gear_is_found_and_needs_time(); the_automatic_gearbox_of_the_drive(); no_match_means_no_gear(); clutch_stop_and_lost_data_clear_the_gear();
    acceleration_between_samples_is_corrected(); slow_roll_at_idle_is_not_a_gear(); simulated_drives();
    printf("%d checks, %d failed\n", checks, failures); return failures != 0;
}
