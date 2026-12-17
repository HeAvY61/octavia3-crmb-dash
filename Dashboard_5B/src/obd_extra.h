#pragma once

#include <stdint.h>

#include "dpf_analysis.h"
#include "obd_client.h"

/*
 * The meaning of the Mode 01 answers that ObdClient keeps as bytes (ObdExtra).
 *
 * The formulas are those of SAE J1979, as published by several free sources; the
 * text of the standard was not available. 01 69, 01 77 and 01 8B were never compared
 * with another tester on this car, so the log also keeps all their bytes. V12.9: the same
 * for 01 34 and 01 4F, not seen on the car yet. Bit 0 of 01 8B was right on 2026-12-15.
 *
 * 01 8B, aftertreatment status, 7 bytes: A = what the ECU offers, one bit for each
 * field; B bit 0 = DPF regeneration in progress, bit 1 = active (0 = passive);
 * C = how close the next regeneration is, 0...100 %; D E = average time between
 * regenerations, minutes; F G = average distance, km.
 *
 * No Arduino dependency: tests/test_obd_extra.cpp.
 */

constexpr uint8_t EXTRA_VALUE_COUNT = 20;
// V13.3: from here on the study values; their columns are the last ones in the log.
constexpr uint8_t FIRST_STUDY_VALUE = 13;

// Column name, with its unit. Constant text.
const char *extraValueName(uint8_t index);
uint8_t extraValueDecimals(uint8_t index);
// all: one entry for each ObdExtra; length 0 = no answer. false: no answer, another
// length than the standard one or a field that the ECU does not offer.
bool extraValue(uint8_t index, const ObdExtraData *all, float &value);

// Air flow, g/s, from 01 10. False: not known.
bool extraAirFlow(const ObdExtraData *all, float &gramsPerSecond);
// The air outside, from 01 46. False: not known.
bool extraAmbientAir(const ObdExtraData *all, float &degreesC);
// Lambda from 01 34, bytes A B, on the scale given by 01 4F, byte A (0 = the usual 2).
// full: at the end of the scale, so the real lambda may be larger. False: not known.
bool extraLambda(const ObdExtraData *all, float &lambda, bool &full);
// V13.7: the answer it comes from, 01 34 or 01 24.
ObdExtra lambdaSource(const ObdExtraData *all);

// The regeneration bit of an 01 8B answer.
DpfRegenSignal extraRegenSignal(const ObdExtraData &aftertreatment);
