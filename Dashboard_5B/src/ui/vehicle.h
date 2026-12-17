#pragma once
// V13.9: which car this is, said once in the log. Included once, from the sketch, in the order given there.

// Written in loop(); the LVGL task and the network read the copy under the lock.
VehicleMemory vehicle_memory;
portMUX_TYPE vehicle_mux = portMUX_INITIALIZER_UNLOCKED;
Vehicle vehicle_shown;
// The limits of dpf_analysis.cpp are used only on the engine they were written for. false also
// until the ECU has said its lists: a verdict that is not this car's is never shown.
volatile bool vehicle_limits_known = false;

Vehicle current_vehicle() {
    portENTER_CRITICAL(&vehicle_mux);
    const Vehicle vehicle = vehicle_shown;
    portEXIT_CRITICAL(&vehicle_mux);
    return vehicle;
}

// From loop(). The signs come one by one in the first seconds; the log gets one line, once
// they have settled, and another one only if something changes later.
// The CAR marker of the capture; "" until the car is known. Written again after every INFO
// (ui/capture.h), so that a capture file begun later starts with it too.
char vehicle_capture_text[181] = "";

void update_vehicle() {
    static uint32_t checkedMs = 0, changedMs = 0;
    static bool changed = false;
    const uint32_t now = millis();
    if (static_cast<uint32_t>(now - checkedMs) < 250U) return;
    checkedMs = now;

    VehicleSigns signs;
    ObdModuleData data;
    signs.masksKnown = obdClient.masks(signs.mask20, signs.mask60);
    signs.gearboxAnswers = obdClient.gearboxAnswers();
    if (obdClient.module(ObdModule::EngineCode, now, 0, data) && data.length == 4) memcpy(signs.engineCode, data.data, 4);
    if (obdClient.module(ObdModule::Vin, now, 0, data) && data.length == 17) memcpy(signs.vin, data.data, 17);
    if (vehicle_memory.update(signs)) {
        const Vehicle &vehicle = vehicle_memory.vehicle();
        vehicle_limits_known = engineSheet(vehicle.engine).limitsKnown;
        portENTER_CRITICAL(&vehicle_mux);
        vehicle_shown = vehicle;
        portEXIT_CRITICAL(&vehicle_mux);
        changed = true;
        changedMs = now;
    }
    const bool asked = obdClient.moduleState(ObdModule::EngineCode) != ObdState::Waiting &&
                       obdClient.moduleState(ObdModule::Vin) != ObdState::Waiting;
    if (!changed || static_cast<uint32_t>(now - changedMs) < (asked ? 1000U : 30000U)) return;
    changed = false;
    char line[LOG_EVENT_TEXT];
    // DASH_LOG_VIN 0: the VIN stays only in the memory of the board, for the make, model and year.
    const char *vin = DASH_LOG_VIN ? vehicle_memory.vin() : "";
    describeVehicleForLog(vehicle_memory.vehicle(), vin, line, sizeof(line));
    log_first_event("MASINA", line);
    describeVehicleForCapture(vehicle_memory.vehicle(), vin, vehicle_capture_text, sizeof(vehicle_capture_text));
    canCapture.marker("CAR,%s", vehicle_capture_text);
}
