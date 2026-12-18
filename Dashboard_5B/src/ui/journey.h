#pragma once
// Trip, regenerations and the pressure offset, counted in loop(). Included once, from the sketch, in the order given there.

// The offset of the raw DPF pressure: measured with the engine stopped, kept in NVS. The
// event also says how warm the engine is and for how long it has been stopped: the value was
// 5 after a drive and 0 before another one, and the reason is not known.
void update_dpf_raw_offset() {
    static bool wasStopped = false;
    static uint32_t stoppedMs = 0;
    const uint32_t now = millis();
    const bool stopped = obdClient.zeroRpm(now);
    if (stopped && !wasStopped) stoppedMs = now;
    wasStopped = stopped;
    int16_t raw = 0;
    uint32_t atMs = 0;
    const bool hasRaw = obdClient.rawPressure(now, raw, atMs);
    if (!dpf_raw_offset.update(stopped, hasRaw, raw, atMs)) return;
    if (settings_preferences_ready) settings_preferences.putShort("dpfraw0", dpf_raw_offset.value());
    char text[128], water[8] = "--";
    float coolant = 0;
    if (obdClient.value(ObdSignal::CoolantTemp, now, coolant)) snprintf(water, sizeof(water), "%.0f", static_cast<double>(coolant));
    snprintf(text, sizeof(text), "offset 22 14F5 with the engine stopped: %d hPa (unconfirmed), coolant %s C, stopped for %lu s",
             dpf_raw_offset.value(), water, static_cast<unsigned long>((now - stoppedMs) / 1000));
    log_event("DPF", text);
}

// 01 8B for the DPF verdict, and an event with all its bytes when its state changes.
void update_ecu_regen() {
    static uint8_t logged[3] = {}; // length, support byte, status byte
    ObdExtraData answer;
    const bool known = obdClient.extra(ObdExtra::Aftertreatment, millis(), answer);
    const DpfRegenSignal signal = known ? extraRegenSignal(answer) : DpfRegenSignal::Unknown;
    ecu_regen_signal = signal;
    if (!known || (logged[0] == answer.length && logged[1] == answer.data[0] && logged[2] == answer.data[1])) return;
    logged[0] = answer.length;
    logged[1] = answer.data[0];
    logged[2] = answer.data[1];
    char text[128];
    int used = snprintf(text, sizeof(text), "01 8B -> 41 8B");
    for (uint8_t i = 0; i < answer.length; ++i) used += snprintf(text + used, sizeof(text) - used, " %02X", answer.data[i]);
    snprintf(text + used, sizeof(text) - used, " = %s",
             signal == DpfRegenSignal::On ? "regeneration running" :
             signal == DpfRegenSignal::Off ? "no regeneration" : "unknown format");
    log_event("DPF", text);
}

// ---- Trip and regenerations: counted here, from the values that are read anyway.
void log_regeneration(const RegenRecord &record) {
    char text[160];
    char duration[DURATION_SIZE];
    char soot[32] = "--", hottest[12] = "--";
    if (record.hottestC != RegenRecord::NO_VALUE) snprintf(hottest, sizeof(hottest), "%d C", record.hottestC);
    if (record.sootStart != RegenRecord::NO_VALUE && record.result == RegenResult::Running)
        snprintf(soot, sizeof(soot), "%.1f g", record.sootStart / 10.0);
    else if (record.sootStart != RegenRecord::NO_VALUE)
        snprintf(soot, sizeof(soot), "%.1f -> %.1f g", record.sootStart / 10.0, record.sootEnd / 10.0);
    formatDuration(duration, sizeof(duration), record.durationS, Language::En);
    if (record.result == RegenResult::Running) snprintf(text, sizeof(text), "started; measured soot %s", soot);
    else snprintf(text, sizeof(text), "%s; duration %s, distance %.1f km, measured soot %s, maximum %s", regenResultName(record.result),
                  duration, record.distanceM / 1000.0, soot, hottest);
    usbLog.printf("REGEN: %s\n", text);
    log_event("REGEN", text);
}

// V13.5: for the study of the rule after which the ECU sets them back (src/regen_counters.h).
void log_counters(uint32_t now, bool running, bool regenerating, bool regenEnded) {
    CountersInput in;
    in.nowMs = now;
    in.running = running;
    in.regenerating = regenerating;
    in.regenEnded = regenEnded;
    in.hasKm = obdClient.sample(ObdSignal::DpfDistance, now, in.km, in.kmAtMs);
    in.hasSoot = obdClient.sample(ObdSignal::SootCalculated, now, in.sootG, in.sootAtMs);
    CountersNote note;
    if (!regen_counters.update(in, note)) return;
    const auto change = [](char *out, size_t size, bool hasBefore, float before, bool has, float value) {
        if (!has) snprintf(out, size, "--");
        else if (!hasBefore || fabsf(value - before) < 0.05f) snprintf(out, size, "%.1f", static_cast<double>(value));
        else snprintf(out, size, "%.1f -> %.1f", static_cast<double>(before), static_cast<double>(value));
    };
    const char *const events[] = {"engine start", "end of regeneration", "the counter dropped", "the calculated soot dropped"};
    char text[160], km[24], soot[24], measured[12] = "--";
    change(km, sizeof(km), note.hasKmBefore, note.kmBefore, note.hasKm, note.km);
    change(soot, sizeof(soot), note.hasSootBefore, note.sootBefore, note.hasSoot, note.sootG);
    float value = 0;
    if (obdClient.value(ObdSignal::SootMeasured, now, value)) snprintf(measured, sizeof(measured), "%.1f", static_cast<double>(value));
    snprintf(text, sizeof(text), "%s; counter since regeneration %s km, calculated soot %s g, measured %s g",
             events[static_cast<uint8_t>(note.event)], km, soot, measured);
    usbLog.printf("COUNTER: %s\n", text);
    log_event("COUNTER", text);
}

// V13.2: the board keeps only the last 8 trips; on the card they all stay.
void log_trip(uint8_t which, const TripData &trip) {
    const char *const names[TripHistory::TRIPS] = {"Now", "Trip A", "Trip B"};
    char text[LOG_EVENT_TEXT], duration[DURATION_SIZE], start[20] = "--", fuel[16] = "--";
    if (trip.startSec != 0) {
        const CalendarTime time = calendarTime(trip.startSec);
        snprintf(start, sizeof(start), "%02u.%02u.%04u %02u:%02u", time.day, time.month, time.year, time.hour, time.minute);
    }
    float liters = 0;
    bool upperLimit = false;
    if (TripMeter::consumption(trip, liters, upperLimit))
        snprintf(fuel, sizeof(fuel), "%s%.1f", upperLimit ? "<" : "", static_cast<double>(liters));
    formatDuration(duration, sizeof(duration), trip.runningS, Language::En);
    snprintf(text, sizeof(text), "%s ended; started %s, distance %.1f km, duration %s, average %.0f km/h, estimated consumption %s l/100 km", names[which], start,
             trip.distanceM / 1000.0, duration, static_cast<double>(TripMeter::averageKmh(trip)), fuel);
    usbLog.printf("TRIP: %s\n", text);
    log_event("TRIP", text);
}

// "trip" is the one of V12.9, so that the older version finds it too. A and B are together.
void save_trip(uint8_t which) {
    if (!settings_preferences_ready) return;
    if (which == 0) {
        settings_preferences.putBytes("trip", &trip_meters[0].data(), sizeof(TripData));
        return;
    }
    const TripData manual[2] = {trip_meters[1].data(), trip_meters[2].data()};
    settings_preferences.putBytes("tripab", manual, sizeof(manual));
}

// The last values, for the next start without the car: together with the running trip, so that
// the flash is not written at other moments, and when a regeneration ends.
void save_last_values() {
    if (settings_preferences_ready && !last_values.empty()) settings_preferences.putBytes("last", &last_values.data(), sizeof(LastValuesData));
}

void keep_last_values(uint32_t now, uint32_t clockSec) {
    if (!obdClient.isOnline(now)) return;
    for (uint8_t i = 0; i < static_cast<uint8_t>(ObdSignal::Count); ++i)
        last_values.note(static_cast<ObdSignal>(i), obdClient.reading(static_cast<ObdSignal>(i), now), now);
    float ambient = 0;
    ObdExtraData extras[OBD_EXTRA_COUNT];
    obdClient.extra(ObdExtra::AmbientTemp, now, extras[static_cast<uint8_t>(ObdExtra::AmbientTemp)]);
    if (extraAmbientAir(extras, ambient)) last_values.noteAmbient(ambient, now);
    last_values.keep(now, clockSec);
}

void save_trip_history() {
    if (settings_preferences_ready) settings_preferences.putBytes("triph", &trip_history.data(), sizeof(TripHistoryData));
}

void save_regenerations() {
    if (settings_preferences_ready) settings_preferences.putBytes("regens", &regen_history.data(), sizeof(RegenData));
}

// false: nothing stored, or of another size.
bool read_stored(const char *key, void *data, size_t size) {
    return settings_preferences.getBytesLength(key) == size && settings_preferences.getBytes(key, data, size) == size;
}

// Asked from the Card page. The trips still counted and the regeneration that is running stay.
void clear_histories(uint8_t which) {
    if ((which & CLEAR_TRIPS) != 0 && trip_history.clear()) {
        save_trip_history();
        log_event("TRIP", "history cleared from the Card page");
    }
    if ((which & CLEAR_REGENERATIONS) != 0 && regen_history.clear()) {
        save_regenerations();
        log_event("REGEN", "history cleared from the Card page");
    }
}

void restore_journey() {
    TripData now, manual[2];
    if (read_stored("trip", &now, sizeof(now)) && TripMeter::valid(now)) trip_meters[0].restore(now);
    if (read_stored("tripab", manual, sizeof(manual)))
        for (uint8_t i = 0; i < 2; ++i)
            if (TripMeter::valid(manual[i])) trip_meters[i + 1].restore(manual[i]);
    static TripHistoryData history; // not on the stack of setup()
    if (read_stored("triph", &history, sizeof(history)) && TripHistory::valid(history)) trip_history.restore(history);
    LastValuesData last;
    if (read_stored("last", &last, sizeof(last))) last_values.restore(last); // it checks them itself
    static RegenData regens;
    if (read_stored("regens", &regens, sizeof(regens)) && RegenHistory::valid(regens) &&
        regen_history.restore(regens)) save_regenerations();
}

// What the trips and the consumption are calculated from. "extras" is also used for the page.
TripInput read_trip_input(uint32_t now, uint32_t clockSec, bool running, ObdExtraData (&extras)[OBD_EXTRA_COUNT], bool &cutNow) {
    TripInput trip;
    trip.nowMs = now;
    trip.clockSec = clockSec;
    trip.running = running;
    trip.hasSpeed = obdClient.sample(ObdSignal::Speed, now, trip.speed, trip.speedAtMs);
    for (ObdExtra which : {ObdExtra::AirFlow, ObdExtra::Lambda, ObdExtra::LambdaVoltage, ObdExtra::AmbientTemp}) obdClient.extra(which, now, extras[static_cast<uint8_t>(which)]);
    static ObdExtraData scale; // a constant of the ECU: kept after the first answer
    ObdExtraData &scaleNow = extras[static_cast<uint8_t>(ObdExtra::LambdaScale)];
    if (obdClient.extra(ObdExtra::LambdaScale, now, scaleNow)) scale = scaleNow;
    scaleNow = scale;
    FuelReadings fuel;
    fuel.known = extraAirFlow(extras, fuel.airGs) && extraLambda(extras, fuel.lambda, fuel.lambdaFull);
    fuel.airAtMs = obdClient.extraAtMs(ObdExtra::AirFlow);
    fuel.lambdaAtMs = obdClient.extraAtMs(lambdaSource(extras));
    float load = 0;
    fuel.fuelCut = trip.hasSpeed && trip.speed > 0.0f && obdClient.value(ObdSignal::EngineLoad, now, load) && load < 0.5f;
    fuel_pair.update(fuel, trip);
    cutNow = fuel.fuelCut;
    return trip;
}

// true: the trip that runs now has been stored.
bool update_trips(const TripInput &trip) {
    const uint8_t resets = trip_resets_requested.exchange(0);
    bool tripSaved = false, manualSaved = false, finished = false;
    for (uint8_t i = 0; i < TripHistory::TRIPS; ++i) {
        const bool restarted = (resets >> i) & 1;
        if (restarted) trip_meters[i].reset(trip.clockSec);
        const bool save = trip_meters[i].update(trip) || restarted;
        (i == 0 ? tripSaved : manualSaved) |= save;
        TripData ended;
        if (trip_meters[i].takeFinished(ended)) log_trip(i, ended); // on the card once, when it is really over
        else if (!trip_meters[i].takeStopped(ended)) continue;
        trip_history.add(i, ended);
        finished = true;
    }
    // The history first: if the power goes now, a trip is there twice at most, never lost.
    if (finished) save_trip_history();
    if (tripSaved) {
        save_trip(0);
        save_last_values();
    }
    if (manualSaved) save_trip(1);
    return tripSaved;
}

RegenInput update_regenerations(uint32_t now, uint32_t clockSec, bool running, bool tripSaved) {
    RegenInput regen;
    regen.nowMs = now;
    regen.clockSec = clockSec;
    regen.silent = listenMode.active() || obdClient.otherTesterActive(now);
    regen.running = running;
    regen.signal = ecu_regen_signal;
    regen.travelledM = trip_meters[0].travelledM();
    regen.hasSoot = obdClient.value(ObdSignal::SootMeasured, now, regen.soot);
    float value = 0;
    regen.hasCounter = obdClient.value(ObdSignal::DpfDistance, now, value);
    regen.counterM = static_cast<double>(value) * 1000.0;
    for (ObdSignal sensor : {ObdSignal::Egt3, ObdSignal::Egt4}) {
        if (!obdClient.value(sensor, now, value)) continue;
        if (!regen.hasHottest || value > regen.hottestC) regen.hottestC = value;
        regen.hasHottest = true;
    }
    const RegenResult before = regen_history.count() == 0 ? RegenResult::Count : regen_history.at(0).result;
    const uint32_t startBefore = regen_history.at(0).startSec;
    const bool wasActive = regen_history.active();
    const bool changed = regen_history.update(regen);
    log_counters(now, running, regen_history.active(), wasActive && !regen_history.active());
    if (changed || (tripSaved && regen_history.active())) save_regenerations();
    if (changed) {
        const RegenRecord &last = regen_history.at(0);
        if (last.result != before || last.startSec != startBefore) {
            log_regeneration(last);
            if (!regen_history.active()) save_last_values();
        }
    }
    return regen;
}

// For the pages: the LVGL task copies it under the same lock.
void publish_journey(const RegenInput &regen, const ObdExtraData (&extras)[OBD_EXTRA_COUNT]) {
    static JourneyView view; // only here; large for the stack
    for (uint8_t i = 0; i < TripHistory::TRIPS; ++i) view.trips[i] = trip_meters[i].data();
    view.history = trip_history.data();
    view.hasAmbient = extraAmbientAir(extras, view.ambientC);
    view.hasFuelNow = fuel_now.known();
    view.fuelPerHour = fuel_now.perHour();
    view.fuelNowLimit = fuel_now.upperLimit();
    view.fuelNow = fuel_now.value();
    view.regens = regen_history.data();
    regen_history.sinceLast(regen, view.sinceM, view.sinceS);
    portENTER_CRITICAL(&journey_mux);
    journey_view = view;
    portEXIT_CRITICAL(&journey_mux);
}

void update_journey() {
    static uint32_t lastMs = 0, clockMs = 0, viewMs = 0, clockSec = 0;
    static bool running = false, started = false;
    const uint32_t now = millis();
    if (started && static_cast<uint32_t>(now - lastMs) < 50U) return;
    lastMs = now;
    if (!started || static_cast<uint32_t>(now - clockMs) >= 1000U) {
        clockMs = now;
        const LogTime clock = current_log_time();
        clockSec = clock_is_trusted(clock) ? static_cast<uint32_t>(logTimeSeconds(clock)) : 0;
        keep_last_values(now, clockSec);
    }

    // An rpm that is late for a moment, for example after a change of page, is not a stop.
    float rpm = 0;
    if (!obdClient.isOnline(now)) running = false;
    else if (obdClient.value(ObdSignal::Rpm, now, rpm)) running = rpm >= 1.0f;

    ObdExtraData extras[OBD_EXTRA_COUNT];
    bool cutNow = false;
    TripInput trip = read_trip_input(now, clockSec, running, extras, cutNow);
    clear_histories(history_clears_requested.exchange(0));
    const bool tripSaved = update_trips(trip);
    trip.fuelCut = cutNow; // on the screen at once, also before the next air flow
    fuel_now.update(trip);
    const RegenInput regen = update_regenerations(now, clockSec, running, tripSaved);

    if (started && static_cast<uint32_t>(now - viewMs) < 500U) return;
    started = true;
    viewMs = now;
    publish_journey(regen, extras);
}
