#pragma once

#include <stddef.h>
#include <stdint.h>

/*
 * V13.9: which car is this? The index of the distinct signs and what each of them decides.
 * No Arduino: it is tested on a PC (tests/test_vehicle.cpp).
 *
 * The signs, from the strongest: the engine code said by the ECU (22 F1AD), then the lists of
 * supported PIDs (the masks 20 and 60, different on the two engines we have driven). The
 * gearbox: a second computer answers at 7E9 only on the automatic one. The VIN only names the
 * make, the model and the year: it says nothing about the engine or the gearbox.
 *
 * To add an engine, add a row in ENGINES (vehicle.cpp) and nothing else. A row can only
 * choose among the requests the program already has; it cannot add one.
 */

enum class EngineId : uint8_t { Unknown, Crmb, Cxxb, Count };
enum class GearboxId : uint8_t { Unknown, Manual, Automatic };
// How the engine was recognised.
enum class EngineProof : uint8_t { None, Masks, Code, Both };

struct EngineSheet {
    EngineId id;
    const char *code;     // the letters of the engine, as the ECU says them
    const char *name;     // for the screen
    uint8_t mask20[4];    // the answer to 01 20
    uint8_t mask60[4];    // the answer to 01 60
    bool limitsKnown;     // the DPF and EGT limits of dpf_analysis.cpp are those of this engine
    bool oilInCluster;    // the ECU refuses the oil; the instrument cluster has it
    const char *automatic; // the name of its automatic gearbox, where we know it
};

// What the board has seen. Everything is optional.
struct VehicleSigns {
    bool masksKnown = false; // both masks below were read
    uint8_t mask20[4] = {}, mask60[4] = {};
    char engineCode[5] = ""; // from 22 F1AD; "" = not said
    bool gearboxAnswers = false;
    char vin[18] = "";       // from 09 02; "" = not said
};

struct VinInfo {
    const char *make = "";  // "" = unknown manufacturer
    const char *model = ""; // "" = unknown model
    uint16_t year = 0;      // 0 = not known
};

struct Vehicle {
    EngineId engine = EngineId::Unknown;
    EngineProof proof = EngineProof::None;
    GearboxId gearbox = GearboxId::Unknown;
    char engineCode[5] = ""; // also for an engine that has no row
    VinInfo vin;
    bool operator==(const Vehicle &other) const;
    bool operator!=(const Vehicle &other) const { return !(*this == other); }
};

const EngineSheet &engineSheet(EngineId id); // Unknown: a sheet without limits
// The masks are taken only when the code is missing or says the same engine: a code that has no
// row means an engine we do not know, even if its masks look like one of ours.
Vehicle recogniseVehicle(const VehicleSigns &signs);
// 17 characters, letters and digits without I, O and Q.
bool vinLooksValid(const char *vin);
VinInfo readVin(const char *vin);

// "Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual". Returns the length; never more than size - 1.
// "manual" is said only for an engine with a sheet: elsewhere a silent gearbox proves nothing.
size_t describeVehicle(const Vehicle &vehicle, bool romanian, char *out, size_t size);
// For the log: the same, with the VIN in front when it is given and wanted.
size_t describeVehicleForLog(const Vehicle &vehicle, const char *vin, char *out, size_t size);
// For the capture marker: "vin=...;make=Skoda;model=Octavia_3;year=2016;engine=CRMB;..." with
// only the characters the capture format allows; a space becomes "_". At most 180 characters.
size_t describeVehicleForCapture(const Vehicle &vehicle, const char *vin, char *out, size_t size);

// Keeps what was recognised while the ECU is silent: the masks are read again after every
// silence, and the car has not changed meanwhile.
class VehicleMemory {
public:
    // true: the answer has changed.
    bool update(const VehicleSigns &signs);
    const Vehicle &vehicle() const { return vehicle_; }
    const char *vin() const { return kept_.vin; } // "" if the car did not say it

private:
    Vehicle vehicle_;
    VehicleSigns kept_;
};
