#include "vehicle.h"

#include <stdio.h>
#include <string.h>

namespace {

// The index. The masks are those received on the two cars (2026-12-15 and 2026-12-17).
constexpr EngineSheet ENGINES[] = {
    {EngineId::Unknown, "", "", {}, {}, false, false, nullptr},
    {EngineId::Crmb, "CRMB", "2.0 TDI", {0xA0, 0x01, 0xB8, 0x01}, {0x02, 0x80, 0x03, 0x01}, true, false, nullptr},
    // Its limits are not known. On 2026-12-17 the value read as ash was 83 g on a car that drives
    // normally: with the limits of the 2.0 TDI the verdict was "Critical", and wrong.
    {EngineId::Cxxb, "CXXB", "1.6 TDI", {0xB8, 0x01, 0xA0, 0x01}, {0x02, 0x00, 0x03, 0x01}, false, true, "DSG 7 (DQ200)"},
};
static_assert(sizeof(ENGINES) / sizeof(ENGINES[0]) == static_cast<size_t>(EngineId::Count), "One sheet for each EngineId");

// The first three characters of the VIN. Public lists; only TMB was seen on our cars.
struct Maker { const char *wmi; const char *make; bool group; }; // group: Volkswagen group, the rules below apply
constexpr Maker MAKERS[] = {
    {"TMB", "Skoda", true}, {"WVW", "Volkswagen", true}, {"WVG", "Volkswagen", true}, {"WV1", "Volkswagen", true},
    {"WV2", "Volkswagen", true}, {"WAU", "Audi", true}, {"WA1", "Audi", true}, {"WUA", "Audi", true}, {"TRU", "Audi", true},
    {"VSS", "Seat", true},
    {"UU1", "Dacia", false}, {"VF1", "Renault", false}, {"VF3", "Peugeot", false}, {"VF7", "Citroen", false},
    {"W0L", "Opel", false}, {"WF0", "Ford", false}, {"WBA", "BMW", false}, {"WDB", "Mercedes-Benz", false},
    {"WDD", "Mercedes-Benz", false}, {"W1K", "Mercedes-Benz", false}, {"ZFA", "Fiat", false}, {"TMA", "Hyundai", false},
    {"KMH", "Hyundai", false}, {"U5Y", "Kia", false}, {"JTD", "Toyota", false}, {"SB1", "Toyota", false},
};
// Characters 7 and 8, in the Volkswagen group. Public lists; only NE was seen on our cars.
struct Model { const char *make; const char *code; const char *name; };
constexpr Model MODELS[] = {
    {"Skoda", "NE", "Octavia 3"}, {"Skoda", "5E", "Octavia 3"}, {"Skoda", "NX", "Octavia 4"}, {"Skoda", "1Z", "Octavia 2"},
    {"Skoda", "NJ", "Fabia 3"}, {"Skoda", "5J", "Fabia 2"}, {"Skoda", "NH", "Rapid"}, {"Skoda", "NS", "Kodiaq"},
    {"Skoda", "NU", "Karoq"}, {"Skoda", "3V", "Superb 3"}, {"Skoda", "3T", "Superb 2"},
    {"Volkswagen", "AU", "Golf 7"}, {"Volkswagen", "5G", "Golf 7"}, {"Volkswagen", "1K", "Golf 5/6"},
    {"Volkswagen", "3G", "Passat B8"}, {"Volkswagen", "3C", "Passat B6/B7"}, {"Volkswagen", "AW", "Polo 6"},
    {"Volkswagen", "6R", "Polo 5"}, {"Volkswagen", "6C", "Polo 5"}, {"Volkswagen", "5N", "Tiguan 1"},
    {"Volkswagen", "AD", "Tiguan 2"}, {"Volkswagen", "1T", "Touran"},
    {"Seat", "5F", "Leon 3"}, {"Seat", "KJ", "Ibiza 5"}, {"Seat", "6J", "Ibiza 4"},
    {"Audi", "8V", "A3 (8V)"}, {"Audi", "8P", "A3 (8P)"}, {"Audi", "8K", "A4 B8"}, {"Audi", "8W", "A4 B9"}, {"Audi", "4G", "A6 C7"},
};

bool sameMask(const uint8_t *a, const uint8_t *b) { return memcmp(a, b, 4) == 0; }

bool codeLooksValid(const char *code) {
    if (strlen(code) != 4) return false;
    for (const char *c = code; *c != '\0'; ++c)
        if (!((*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9'))) return false;
    return true;
}

// Character 10: 1-9 = 2001-2009, A-Y without I, O, Q, U and Z = 2010-2030. Older cars have no OBD on CAN.
uint16_t modelYear(char c) {
    if (c >= '1' && c <= '9') return static_cast<uint16_t>(2000 + (c - '0'));
    constexpr char LETTERS[] = "ABCDEFGHJKLMNPRSTVWXY";
    const char *at = c == '\0' ? nullptr : strchr(LETTERS, c);
    return at == nullptr ? 0 : static_cast<uint16_t>(2010 + (at - LETTERS));
}

const char *gearboxName(const Vehicle &vehicle, bool romanian) {
    if (vehicle.gearbox == GearboxId::Manual) return vehicle.engine == EngineId::Unknown ? "" : romanian ? "manuala" : "manual";
    if (vehicle.gearbox != GearboxId::Automatic) return "";
    const char *known = engineSheet(vehicle.engine).automatic;
    return known != nullptr ? known : romanian ? "automata" : "automatic";
}

// Adds ", text" (without the comma at the start). Nothing for an empty text.
void add(char *out, size_t size, size_t &length, const char *text) {
    if (text[0] == '\0' || size == 0) return;
    const int written = snprintf(out + length, size - length, "%s%s", length == 0 ? "" : ", ", text);
    if (written > 0) length = length + static_cast<size_t>(written) < size ? length + static_cast<size_t>(written) : size - 1;
}

size_t describe(const Vehicle &vehicle, bool romanian, char *out, size_t size) {
    if (size == 0) return 0;
    out[0] = '\0';
    size_t length = 0;
    char part[40];
    snprintf(part, sizeof(part), "%s%s%s", vehicle.vin.make, vehicle.vin.model[0] != '\0' ? " " : "", vehicle.vin.model);
    add(out, size, length, part);
    if (vehicle.vin.year != 0) {
        snprintf(part, sizeof(part), "%u", vehicle.vin.year);
        add(out, size, length, part);
    }
    const EngineSheet &sheet = engineSheet(vehicle.engine);
    if (vehicle.engine != EngineId::Unknown) snprintf(part, sizeof(part), "%s %s", sheet.name, sheet.code);
    else if (vehicle.engineCode[0] != '\0') snprintf(part, sizeof(part), romanian ? "motor %s, fara fisa" : "engine %s, no sheet", vehicle.engineCode);
    else snprintf(part, sizeof(part), "%s", romanian ? "motor necunoscut" : "unknown engine");
    add(out, size, length, part);
    add(out, size, length, gearboxName(vehicle, romanian));
    return length;
}

} // namespace

bool Vehicle::operator==(const Vehicle &other) const {
    return engine == other.engine && proof == other.proof && gearbox == other.gearbox && strcmp(engineCode, other.engineCode) == 0 &&
           strcmp(vin.make, other.vin.make) == 0 && strcmp(vin.model, other.vin.model) == 0 && vin.year == other.vin.year;
}

const EngineSheet &engineSheet(EngineId id) {
    return ENGINES[id < EngineId::Count ? static_cast<uint8_t>(id) : 0];
}

Vehicle recogniseVehicle(const VehicleSigns &signs) {
    Vehicle vehicle;
    EngineId byMasks = EngineId::Unknown, byCode = EngineId::Unknown;
    const bool coded = codeLooksValid(signs.engineCode);
    for (const EngineSheet &sheet : ENGINES) {
        if (sheet.id == EngineId::Unknown) continue;
        if (signs.masksKnown && sameMask(sheet.mask20, signs.mask20) && sameMask(sheet.mask60, signs.mask60)) byMasks = sheet.id;
        if (coded && strcmp(sheet.code, signs.engineCode) == 0) byCode = sheet.id;
    }
    if (coded) {
        snprintf(vehicle.engineCode, sizeof(vehicle.engineCode), "%s", signs.engineCode);
        vehicle.engine = byCode;
        if (byCode != EngineId::Unknown) vehicle.proof = byMasks == byCode ? EngineProof::Both : EngineProof::Code;
    } else if (byMasks != EngineId::Unknown) {
        vehicle.engine = byMasks;
        vehicle.proof = EngineProof::Masks;
        snprintf(vehicle.engineCode, sizeof(vehicle.engineCode), "%s", engineSheet(byMasks).code);
    }
    vehicle.gearbox = signs.gearboxAnswers ? GearboxId::Automatic : signs.masksKnown ? GearboxId::Manual : GearboxId::Unknown;
    vehicle.vin = readVin(signs.vin);
    return vehicle;
}

bool vinLooksValid(const char *vin) {
    if (vin == nullptr || strlen(vin) != 17) return false;
    for (const char *c = vin; *c != '\0'; ++c) {
        const bool letter = *c >= 'A' && *c <= 'Z' && *c != 'I' && *c != 'O' && *c != 'Q';
        if (!letter && !(*c >= '0' && *c <= '9')) return false;
    }
    return true;
}

VinInfo readVin(const char *vin) {
    VinInfo info;
    if (!vinLooksValid(vin)) return info;
    for (const Maker &maker : MAKERS) {
        if (strncmp(maker.wmi, vin, 3) != 0) continue;
        info.make = maker.make;
        if (!maker.group) return info;
        info.year = modelYear(vin[9]);
        for (const Model &model : MODELS)
            if (strcmp(model.make, maker.make) == 0 && strncmp(model.code, vin + 6, 2) == 0) info.model = model.name;
        return info;
    }
    return info;
}

size_t describeVehicle(const Vehicle &vehicle, bool romanian, char *out, size_t size) { return describe(vehicle, romanian, out, size); }

size_t describeVehicleForLog(const Vehicle &vehicle, const char *vin, char *out, size_t size) {
    if (size == 0) return 0;
    size_t length = 0;
    out[0] = '\0';
    if (vinLooksValid(vin)) {
        const int written = snprintf(out, size, "VIN %s; ", vin);
        length = written > 0 && static_cast<size_t>(written) < size ? static_cast<size_t>(written) : size - 1;
    }
    length += describe(vehicle, false, out + length, size - length);
    constexpr const char *PROOFS[] = {"", " (from the lists)", " (code told by the ECU)", " (code and lists)"};
    const char *limits = vehicle.engine == EngineId::Unknown ? "; no limits: the values stay white" :
                         engineSheet(vehicle.engine).limitsKnown ? "; limits from the guide" : "; unknown limits: the values stay white";
    const int written = snprintf(out + length, size - length, "%s%s", PROOFS[static_cast<uint8_t>(vehicle.proof)], limits);
    if (written > 0) length = length + static_cast<size_t>(written) < size ? length + static_cast<size_t>(written) : size - 1;
    return length;
}

size_t describeVehicleForCapture(const Vehicle &vehicle, const char *vin, char *out, size_t size) {
    if (size == 0) return 0;
    out[0] = '\0';
    size_t length = 0;
    // key=value; a run of other characters in the value becomes one "_", none at its end.
    const auto field = [&](const char *key, const char *value) {
        if (value == nullptr || value[0] == '\0') return;
        char text[48];
        size_t n = 0;
        for (const char *c = value; *c != '\0' && n + 1 < sizeof(text); ++c) {
            const bool plain = (*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || strchr(".:+-", *c) != nullptr;
            if (plain) text[n++] = *c;
            else if (n > 0 && text[n - 1] != '_') text[n++] = '_';
        }
        while (n > 0 && text[n - 1] == '_') --n;
        text[n] = '\0';
        const int written = snprintf(out + length, size - length, "%s%s=%s", length == 0 ? "" : ";", key, text);
        if (written > 0) length = length + static_cast<size_t>(written) < size ? length + static_cast<size_t>(written) : size - 1;
    };
    if (vinLooksValid(vin)) field("vin", vin);
    field("make", vehicle.vin.make);
    field("model", vehicle.vin.model);
    char year[8] = "";
    if (vehicle.vin.year != 0) snprintf(year, sizeof(year), "%u", vehicle.vin.year);
    field("year", year);
    const EngineSheet &sheet = engineSheet(vehicle.engine);
    field("engine", vehicle.engineCode);
    field("engine_name", sheet.name);
    const bool automatic = vehicle.gearbox == GearboxId::Automatic;
    field("gearbox", automatic ? "automatic" : vehicle.gearbox == GearboxId::Manual && vehicle.engine != EngineId::Unknown ? "manual" : "unknown");
    if (automatic) field("gearbox_name", sheet.automatic);
    constexpr const char *PROOFS[] = {"none", "lists", "code", "code+lists"};
    field("proof", PROOFS[static_cast<uint8_t>(vehicle.proof)]);
    field("limits", sheet.limitsKnown ? "1" : "0");
    return length;
}

bool VehicleMemory::update(const VehicleSigns &signs) {
    if (signs.masksKnown) {
        kept_.masksKnown = true;
        memcpy(kept_.mask20, signs.mask20, 4);
        memcpy(kept_.mask60, signs.mask60, 4);
    }
    if (signs.engineCode[0] != '\0') memcpy(kept_.engineCode, signs.engineCode, sizeof(kept_.engineCode));
    if (vinLooksValid(signs.vin)) memcpy(kept_.vin, signs.vin, sizeof(kept_.vin));
    kept_.gearboxAnswers = kept_.gearboxAnswers || signs.gearboxAnswers;
    const Vehicle now = recogniseVehicle(kept_);
    if (now == vehicle_) return false;
    vehicle_ = now;
    return true;
}
