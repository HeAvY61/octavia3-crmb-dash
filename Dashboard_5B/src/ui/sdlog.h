#pragma once
// The log row, once per second. Included once, from the sketch, in the order given there.

#if DASH_SD_LOG
// One row per second, only while the ECU answers. Runs in loop(), without
// LVGL. The verdict has its own filter: the page's filter belongs to the LVGL task.
void update_sd_log() {
    static bool logging = false;
    static uint32_t lastRowMs = 0;
    static uint32_t loggedBusOff = 0;
    static DpfVerdictFilter filter;
    static DpfLevel loggedLevel = DpfLevel::Unknown;
    static const char *loggedHeadline = "Not enough data";
    static uint32_t lastKnownMs = 0;

    const uint32_t now = millis();
    // The current time, once per second, also without the ECU: the logger
    // deletes old sessions only with a trusted time (RTC read and advancing).
    static uint32_t lastClockMs = 0;
    static bool clockGiven = false;
    if (!clockGiven || static_cast<uint32_t>(now - lastClockMs) >= 1000U) {
        clockGiven = true;
        lastClockMs = now;
        const LogTime clock = current_log_time();
        sdLogger.setClock(clock, clock.rtcValid && rtc_advances());
    }

    char text[160];
    const CanStatistics &stats = canManager.statistics();
    if (stats.busOffEvents != loggedBusOff) {
        loggedBusOff = stats.busOffEvents;
        snprintf(text, sizeof(text), "bus-off: %lu de la pornire", static_cast<unsigned long>(loggedBusOff));
        log_event("CAN", text);
    }

    if (!obdClient.isOnline(now)) {
        logging = false;
        return;
    }
    if (!logging) {
        logging = true;
        filter.reset();
        lastRowMs = now - 1000U;
        lastKnownMs = now;
    }
    const uint32_t elapsed = now - lastRowMs;
    if (elapsed < 1000U) return;
    lastRowMs = elapsed < 2000U ? lastRowMs + 1000U : now; // keeps the phase, without bursts

    LogRow row;
    row.time = current_log_time();
    for (uint8_t i = 0; i < static_cast<uint8_t>(ObdSignal::Count); ++i)
        row.readings[i] = obdClient.reading(static_cast<ObdSignal>(i), now);
    DpfInput input;
    fill_real_exhaust(now, input);
    row.readings[static_cast<uint8_t>(ObdSignal::DpfPressure)] = input.at(DpfRow::Pressure); // the one of the verdict
    for (uint8_t i = 0; i < OBD_EXTRA_COUNT; ++i) obdClient.extra(static_cast<ObdExtra>(i), now, row.extras[i]);
    const DpfAnalysis &verdict = filter.update(analyzeDpf(input), now);
    row.dpfLevel = static_cast<uint8_t>(verdict.level);
    snprintf(row.dpfReason, sizeof(row.dpfReason), "%s", romanianText(verdict.lines[0]));
    row.canFrames = stats.receivedFrames;
    row.canErrors = stats.busErrors;
    row.requests = obdClient.requestCount();
    row.responses = obdClient.responseCount();
    row.rpmPerKmh = gear_estimator.measured();
    row.gear = gear_estimator.gear();
    row.automatic = gear_estimator.automatic();
    // V13.9: the bytes of the cluster and of the gearbox, for the comparison after a drive.
    static_assert(LogRow::GEAR_REVERSE == GearboxGear::REVERSE, "The same code for R");
    ObdModuleData byte;
    if (obdClient.module(ObdModule::ClusterOil, now, CLUSTER_OIL_MAX_AGE_MS, byte)) row.hasClusterOil = clusterOilC(byte.data[0], row.clusterOilC);
    if (obdClient.module(ObdModule::Gear, now, GEARBOX_GEAR_MAX_AGE_MS, byte)) row.gearRaw = byte.data[0];
    if (obdClient.module(ObdModule::Clutch1, now, CLUSTER_OIL_MAX_AGE_MS, byte)) row.clutch1Raw = byte.data[0];
    if (obdClient.module(ObdModule::Clutch2, now, CLUSTER_OIL_MAX_AGE_MS, byte)) row.clutch2Raw = byte.data[0];
    row.gearShown = gear_shown;
    uint32_t rawAtMs = 0;
    row.hasRawPressure = obdClient.rawPressure(now, row.rawPressure, rawAtMs);
    row.hasRawOffset = true; // the one in use, also before it is measured
    row.rawOffset = dpf_raw_offset.value();
    const auto age = [now, &row](ObdExtra which) { // 0 also for an answer newer than "now"
        if (row.extras[static_cast<uint8_t>(which)].length == 0) return LogRow::NO_AGE;
        const uint32_t ms = now - obdClient.extraAtMs(which);
        return ms > INT32_MAX ? 0U : ms;
    };
    row.airAgeMs = age(ObdExtra::AirFlow);
    row.lambdaAgeMs = age(lambdaSource(row.extras));
    float load = 0;
    uint32_t loadAtMs = 0;
    if (obdClient.sample(ObdSignal::EngineLoad, now, load, loadAtMs)) row.loadAgeMs = now - loadAtMs > INT32_MAX ? 0U : now - loadAtMs;
    const TripData &trip = trip_meters[0].data();
    row.page = current_page_index;
    row.tripM = trip.distanceM;
    row.tripFuelG = trip.fuelG;
    row.tripFuelM = trip.fuelM;
    row.hasFuelNow = fuel_now.known();
    row.fuelNowGs = fuel_now.gramsPerSecond();
    row.pictures = frame_stats.perSecond();
    sdLogger.row(row);

    // When a page is opened and when the ECU returns, data is missing for a
    // few seconds. This short gap shows on the rows, but not as an event.
    if (verdict.level != DpfLevel::Unknown) lastKnownMs = now;
    else if (static_cast<uint32_t>(now - lastKnownMs) < 30000U) return;
    if (verdict.level == loggedLevel) return;
    snprintf(text, sizeof(text), "%s -> %s: %s", romanianText(loggedHeadline), romanianText(verdict.headline),
             romanianText(verdict.lines[0]));
    log_event("DPF", text);
    loggedLevel = verdict.level;
    loggedHeadline = verdict.headline;
}
#endif
