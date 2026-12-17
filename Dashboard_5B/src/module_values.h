#pragma once

#include <stdint.h>

/*
 * V13.9: what the bytes read from the instrument cluster and from the automatic gearbox mean
 * (obd/modules.h). The formulas come from public lists and were not seen on our cars, so:
 * the oil is taken only inside a believable range, and the gear said by the gearbox is shown
 * only after it has agreed with the one calculated from engine and road speed.
 * No Arduino: tested on a PC (tests/test_module_values.cpp).
 */

// 22 202F at 714: A - 58 C. false: "no value" (FF) or outside -40...170 C.
bool clusterOilC(uint8_t raw, float &celsius);

// 22 3816 at 7E1: gear = A - 2 in most lists, A - 1 in one of them. The lists also give a byte for
// reverse, park and neutral; those are not shown until a drive has shown them: see setReverse(). Which one holds here is
// found on the road: the scale under which the gearbox names, at least five times each, two
// different gears that the calculation also sees, and is rarely contradicted.
class GearboxGear {
public:
    static constexpr uint8_t NONE = 0;       // "-"
    static constexpr uint8_t REVERSE = 0xFE; // "R", only after setReverse()
    static constexpr uint8_t MIN_MATCHES = 5;

    // A new answer of the gearbox. calculated: 1-7, or 0 when the calculation has no answer.
    void update(uint8_t raw, uint32_t atMs, uint8_t calculated);
    bool confirmed() const { return offset_ != 0; }
    uint8_t offset() const { return offset_; }
    // The byte the gearbox gives in reverse. Not known until a drive shows it in the log:
    // without it "R" is never shown, because park or neutral may sit one below first gear too.
    void setReverse(uint8_t raw) { reverse_ = raw; reverseKnown_ = true; }
    bool hasRaw() const { return has_; }
    uint8_t raw() const { return raw_; }
    // What the screen shows. fresh: the last answer is recent. Until confirmed, and without a
    // recent answer, the calculated gear, as before.
    uint8_t shown(uint8_t calculated, bool fresh) const;

private:
    static constexpr uint8_t SCALES = 2, GEARS = 7;
    bool has_ = false;
    uint8_t raw_ = 0;
    uint32_t atMs_ = 0;
    uint8_t offset_ = 0; // 0: not confirmed yet
    bool reverseKnown_ = false;
    uint8_t reverse_ = 0;
    uint8_t matches_[SCALES][GEARS] = {};
    uint16_t wrong_[SCALES] = {};
};
