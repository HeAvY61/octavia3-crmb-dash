#pragma once
// Everything the board knows now, read once for all the pages. Included once, from the sketch, in the order given there.

const ObdSignal exhaust_signals[DPF_ROW_COUNT] = {
    ObdSignal::SootCalculated, ObdSignal::SootMeasured, ObdSignal::AshMass, ObdSignal::DpfPressure,
    ObdSignal::DpfPressureOffset, ObdSignal::DpfDistance, ObdSignal::RegenLock,
    ObdSignal::Egt1, ObdSignal::Egt3, ObdSignal::Egt4
};

// The regeneration bit of 01 8B. Written in loop(), read in the LVGL task.
volatile DpfRegenSignal ecu_regen_signal = DpfRegenSignal::Unknown;

// The real values for analyzeDpf(), the same for the screen, the warning lights and the log. If the ECU gives no pressure in hPa, ours is used: 22 14F5 minus
// the offset (src/dpf_raw.h): 5 hPa, or the one measured with the engine stopped;
// "standard" stays false.
void fill_real_exhaust(uint32_t now, DpfInput &input) {
    for (uint8_t i = 0; i < DPF_ROW_COUNT; ++i) input.rows[i] = obdClient.reading(exhaust_signals[i], now);
    input.rpm = obdClient.reading(ObdSignal::Rpm, now);
    input.ecuRegen = ecu_regen_signal;
    input.limitsKnown = vehicle_limits_known; // V13.9
    ObdReading &pressure = input.at(DpfRow::Pressure);
    int16_t raw = 0;
    uint32_t atMs = 0;
    bool known = false, rpmKnown = false;
    if (pressure.state == ObdState::Value || DPF_RAW_HPA_PER_UNIT <= 0.0f) return;
    // The pressure and the rpm of the same answer, also when loop() brings a new one now.
    steadyRead([&] { obdClient.rawPressure(now, raw, atMs); return atMs; }, [&] {
        known = obdClient.rawPressure(now, raw, atMs);
        rpmKnown = obdClient.rawPressureRpm(input.pressureRpm.value);
    });
    if (!known) return;
    pressure.value = dpfCorrectedHpa(raw, dpf_raw_offset.value());
    pressure.state = ObdState::Value;
    pressure.standard = false;
    // Judged with the rpm at which it was read; not known = as with the engine stopped.
    input.pressureRpm.state = ObdState::Value;
    if (!rpmKnown) input.pressureRpm.value = 0;
}

constexpr uint32_t CLUSTER_OIL_MAX_AGE_MS = 25000; // asked every 10 s

// Only in the LVGL task or under the mutex. Remade at each refresh of the visible page.
ValueSource value_source;
DpfInput exhaust_input;
ObdReading exhaust_ash_volume;
DpfAnalysis exhaust_analysis;
JourneyView journey_shown;
DpfLevel background_level = DpfLevel::Unknown; // from update_background_verdict(), whatever page is open

// The only place that chooses the source: each of these fills value_source.signals,
// exhaust_input and what comes from the journey. The trips are always the counted ones.
void read_from_ecu(uint32_t now) {
    fill_real_exhaust(now, exhaust_input);
    exhaust_ash_volume = obdClient.reading(ObdSignal::AshVolume, now);
    ValueSource &source = value_source;
    for (uint8_t i = 0; i < static_cast<uint8_t>(ObdSignal::Count); ++i)
        source.signals[i] = obdClient.reading(static_cast<ObdSignal>(i), now);
    source.at(ObdSignal::DpfPressure) = exhaust_input.at(DpfRow::Pressure); // the corrected one
    // V13.9: the oil of the instrument cluster, asked only where the engine has none.
    ObdModuleData oil;
    source.hasClusterOil = obdClient.module(ObdModule::ClusterOil, now, CLUSTER_OIL_MAX_AGE_MS, oil) && clusterOilC(oil.data[0], source.clusterOilC);
    const ObdState asked = obdClient.moduleState(ObdModule::ClusterOil);
    source.clusterOilAsked = asked == ObdState::Waiting || (asked == ObdState::Value && source.hasClusterOil);
    source.hasAmbient = journey_shown.hasAmbient;
    source.ambientC = journey_shown.ambientC;
    source.hasFuelNow = journey_shown.hasFuelNow;
    source.fuelPerHour = journey_shown.fuelPerHour;
    source.fuelNowLimit = journey_shown.fuelNowLimit;
    source.fuelNow = journey_shown.fuelNow;
}

void read_last_values() {
    const auto last = [](ObdSignal signal) {
        ObdReading reading = last_values.at(signal);
        if (reading.state != ObdState::Value) reading.state = ObdState::NoReply;
        reading.standard = true; // where it came from was said while it was new
        return reading;
    };
    for (uint8_t i = 0; i < static_cast<uint8_t>(ObdSignal::Count); ++i) value_source.signals[i] = last(static_cast<ObdSignal>(i));
    for (uint8_t i = 0; i < DPF_ROW_COUNT; ++i) exhaust_input.rows[i] = value_source.at(exhaust_signals[i]);
    exhaust_ash_volume = value_source.at(ObdSignal::AshVolume);
    value_source.hasAmbient = last_values.ambient(value_source.ambientC);
}

void read_demo_values() {
    const DemoValues demo = demoValues(demo_tour.elapsedMs(), demo_tour.step().regenerating);
    ValueSource &source = value_source;
    for (ObdReading &reading : source.signals) reading = ObdReading();
    const auto set = [&source](ObdSignal signal, float value) {
        source.at(signal).value = value;
        source.at(signal).state = ObdState::Value;
    };
    fillDemoExhaust(demo, exhaust_input);
    for (uint8_t i = 0; i < DPF_ROW_COUNT; ++i) source.at(exhaust_signals[i]) = exhaust_input.rows[i];
    set(ObdSignal::Rpm, demo.rpm);
    set(ObdSignal::Speed, demo.speed);
    set(ObdSignal::EngineLoad, demo.loadPercent);
    set(ObdSignal::TorquePercent, demo.torquePercent);
    set(ObdSignal::TorqueReference, 340);
    set(ObdSignal::ManifoldPressure, demo.intakeKpa);
    set(ObdSignal::AmbientPressure, 99);
    set(ObdSignal::CoolantTemp, demo.coolantC);
    set(ObdSignal::OilTemp, demo.oilC);
    set(ObdSignal::IntakeAirTemp, demo.intakeAirC);
    set(ObdSignal::EcuVoltage, demo.batteryV);
    set(ObdSignal::DtcCount, 0);
    exhaust_ash_volume = source.at(ObdSignal::AshVolume);
    source.hasAmbient = source.hasFuelNow = true;
    source.ambientC = 12;
    source.fuelPerHour = demo.gear == 0;
    source.fuelNow = source.fuelPerHour ? 0.6f : 4.8f;
}

void read_values(uint32_t now) {
    portENTER_CRITICAL(&journey_mux);
    journey_shown = journey_view;
    portEXIT_CRITICAL(&journey_mux);

    ValueSource &source = value_source;
    const bool live = mode_is(DataMode::Live), tour = mode_is(DataMode::Tour);
    const TripData &trip = journey_shown.trips[0];
    source.old = !live && !tour;
    source.trip = trip;
    source.averageKmh = TripMeter::averageKmh(trip);
    source.hasConsumption = TripMeter::consumption(trip, source.consumption, source.upperLimit);
    exhaust_input = DpfInput(); // nothing stays from another source
    source.hasFuelNow = source.fuelPerHour = source.fuelNowLimit = false;
    source.hasClusterOil = source.clusterOilAsked = false;
    if (tour) read_demo_values();
    else if (mode_is(DataMode::LastValues)) read_last_values();
    else read_from_ecu(now);
    exhaust_analysis = mode_is(DataMode::LastValues) ? withoutVerdict(exhaust_input) : analyzeDpf(exhaust_input);
    for (uint8_t i = 0; i < DPF_ROW_COUNT; ++i) source.limits[i] = exhaust_analysis.rows[i];

    const RegenData &regens = journey_shown.regens;
    const bool counted = live && regens.count > 0 && regens.records[0].result == RegenResult::Running;
    // Hot sensors alone count only while the ECU does not say: after a regeneration they stay hot.
    const bool deduced = live && background_level == DpfLevel::RegenActive && ecu_regen_signal != DpfRegenSignal::Off;
    const bool regenerating = counted || deduced || (tour && demo_tour.step().regenerating);
    static uint32_t regenSinceMs = 0;
    if (!source.regenerating) regenSinceMs = now;
    source.regenerating = regenerating;
    source.regenS = counted ? regens.records[0].durationS : (now - regenSinceMs) / 1000U;
}

// The ECU is asked more often only for what is on the screen. For the pages with values.
void ask_for(const ValueId *shown, size_t count) {
    obdClient.setWishes(mode_is(DataMode::Live) ? valueWishes(shown, count) : 0);
}
