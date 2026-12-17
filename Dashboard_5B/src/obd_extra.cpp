#include "obd_extra.h"

namespace {

constexpr uint8_t ALWAYS = 0xFF;

struct Field {
    ObdExtra source;
    const char *name;
    uint8_t decimals;
    uint8_t length;     // of the whole answer, exactly
    uint8_t supportBit; // in the first byte; ALWAYS = the PID has no such byte
    uint8_t offset;
    uint8_t width;      // bytes; 0 = the single bit "bit"
    uint8_t bit;
    float factor;
    float bias;
};

constexpr float PERCENT = 100.0f / 255.0f;

constexpr Field FIELDS[] = {
    {ObdExtra::AirFlow, "debit_aer_g_s", 2, 2, ALWAYS, 0, 2, 0, 0.01f, 0},
    {ObdExtra::RailPressure, "presiune_rampa_bar", 1, 2, ALWAYS, 0, 2, 0, 0.1f, 0}, // 10 kPa each
    {ObdExtra::AmbientTemp, "aer_exterior_C", 0, 1, ALWAYS, 0, 1, 0, 1, -40},
    {ObdExtra::Pedal, "pedala_pct", 1, 1, ALWAYS, 0, 1, 0, PERCENT, 0},
    {ObdExtra::Egr, "egr_cerut_pct", 1, 7, 0, 1, 1, 0, PERCENT, 0},
    {ObdExtra::Egr, "egr_masurat_pct", 1, 7, 1, 2, 1, 0, PERCENT, 0},
    {ObdExtra::ChargeAir, "aer_racit_1_C", 0, 5, 0, 1, 1, 0, 1, -40},
    {ObdExtra::ChargeAir, "aer_racit_2_C", 0, 5, 1, 2, 1, 0, 1, -40},
    {ObdExtra::Aftertreatment, "ecu_regenerare_activa", 0, 7, 0, 1, 0, 0, 1, 0},
    {ObdExtra::Aftertreatment, "ecu_regenerare_tip", 0, 7, 1, 1, 0, 1, 1, 0},
    {ObdExtra::Aftertreatment, "ecu_regenerare_prag_pct", 1, 7, 4, 2, 1, 0, PERCENT, 0},
    {ObdExtra::Aftertreatment, "ecu_regenerare_interval_min", 0, 7, 5, 3, 2, 0, 1, 0},
    {ObdExtra::Aftertreatment, "ecu_regenerare_interval_km", 0, 7, 6, 5, 2, 0, 1, 0},
    {ObdExtra::ThrottleAsked, "clapeta_ceruta_pct", 1, 1, ALWAYS, 0, 1, 0, PERCENT, 0}, // FIRST_STUDY_VALUE
    {ObdExtra::Throttle, "clapeta_pct", 1, 1, ALWAYS, 0, 1, 0, PERCENT, 0},
    {ObdExtra::RunTime, "timp_de_la_pornire_s", 0, 2, ALWAYS, 0, 2, 0, 1, 0},
    {ObdExtra::ClearedKm, "km_de_la_stergere_erori", 0, 2, ALWAYS, 0, 2, 0, 1, 0},
    {ObdExtra::ClearedWarmUps, "incalziri_de_la_stergere_erori", 0, 1, ALWAYS, 0, 1, 0, 1, 0},
    {ObdExtra::WarningKm, "km_cu_martor_aprins", 0, 2, ALWAYS, 0, 2, 0, 1, 0},
    {ObdExtra::Coolant2, "lichid_racire_2_C", 0, 3, 1, 2, 1, 0, 1, -40},
};
static_assert(sizeof(FIELDS) / sizeof(FIELDS[0]) == EXTRA_VALUE_COUNT, "EXTRA_VALUE_COUNT");
constexpr uint8_t AIR_FIELD = 0;   // debit_aer_g_s
constexpr uint8_t AMBIENT_FIELD = 2; // aer_exterior_C
constexpr uint8_t REGEN_FIELD = 8; // ecu_regenerare_activa

bool decodeField(const Field &field, const ObdExtraData &answer, float &value) {
    if (answer.length != field.length) return false;
    if (field.supportBit != ALWAYS && ((answer.data[0] >> field.supportBit) & 1) == 0) return false;
    const uint8_t *d = answer.data + field.offset;
    const uint16_t raw = field.width == 0 ? static_cast<uint16_t>((d[0] >> field.bit) & 1) :
                         field.width == 1 ? d[0] : static_cast<uint16_t>((d[0] << 8) | d[1]);
    value = static_cast<float>(raw) * field.factor + field.bias;
    return true;
}

} // namespace

const char *extraValueName(uint8_t index) { return FIELDS[index].name; }
uint8_t extraValueDecimals(uint8_t index) { return FIELDS[index].decimals; }

bool extraValue(uint8_t index, const ObdExtraData *all, float &value) {
    const Field &field = FIELDS[index];
    return decodeField(field, all[static_cast<uint8_t>(field.source)], value);
}

bool extraAirFlow(const ObdExtraData *all, float &gramsPerSecond) { return extraValue(AIR_FIELD, all, gramsPerSecond); }

bool extraAmbientAir(const ObdExtraData *all, float &degreesC) { return extraValue(AMBIENT_FIELD, all, degreesC); }

ObdExtra lambdaSource(const ObdExtraData *all) {
    return all[static_cast<uint8_t>(ObdExtra::Lambda)].length == 0 && all[static_cast<uint8_t>(ObdExtra::LambdaVoltage)].length != 0 ? ObdExtra::LambdaVoltage
                                                                                                                                  : ObdExtra::Lambda;
}

bool extraLambda(const ObdExtraData *all, float &lambda, bool &full) {
    const ObdExtraData &ratio = all[static_cast<uint8_t>(lambdaSource(all))];
    const ObdExtraData &scale = all[static_cast<uint8_t>(ObdExtra::LambdaScale)];
    if (ratio.length != 4 || scale.length != 4) return false;
    const uint16_t raw = static_cast<uint16_t>((ratio.data[0] << 8) | ratio.data[1]);
    const float largest = scale.data[0] == 0 ? 2.0f : static_cast<float>(scale.data[0]);
    lambda = static_cast<float>(raw) * largest / 65535.0f;
    full = raw >= 0xFF00;
    return true;
}

DpfRegenSignal extraRegenSignal(const ObdExtraData &aftertreatment) {
    float active = 0;
    if (!decodeField(FIELDS[REGEN_FIELD], aftertreatment, active)) return DpfRegenSignal::Unknown;
    return active != 0.0f ? DpfRegenSignal::On : DpfRegenSignal::Off;
}
