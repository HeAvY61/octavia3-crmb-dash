#pragma once

#include <stdint.h>

#include "dpf_analysis.h"

/*
 * V13: the seven warning lights of the main page and the message under the gauge.
 *
 * The DPF and EGT lights use the limits and the verdict of src/dpf_analysis. The limits for
 * the coolant and the battery are ours, not from the maker of the car. Everything is off
 * without real values from the ECU. Nothing here changes the page: a regeneration is told
 * only by its light and by a message.
 *
 * No Arduino dependency: tests/test_telltales.cpp.
 */
enum class Telltale : uint8_t { Engine, Dpf, Regen, Coolant, Egt, Battery, Card, Count };
constexpr uint8_t TELLTALE_COUNT = static_cast<uint8_t>(Telltale::Count);

// In the order of importance for the message.
enum class TellColor : uint8_t { Off, Blue, Yellow, Orange, Red };

enum class TellCard : uint8_t { Ok, Missing, Full, Error };

struct TelltaleInput {
    uint32_t nowMs = 0;
    bool live = false; // real values: the ECU answers
    bool hasRpm = false, hasSpeed = false, hasErrors = false, hasCoolant = false, hasBattery = false;
    float rpm = 0, speed = 0, errors = 0, coolantC = 0, batteryV = 0;
    DpfLevel dpf = DpfLevel::Unknown; // the filtered verdict
    const char *dpfReason = "";       // its first line, constant text
    bool regenerating = false;
    DpfLimit egt[3] = {DpfLimit::Missing, DpfLimit::Missing, DpfLimit::Missing};
    TellCard card = TellCard::Ok;
};

struct TellMessage {
    Telltale source = Telltale::Count; // Count: no message
    TellColor color = TellColor::Off;
    const char *text = "";
};

class Telltales {
public:
    static constexpr uint32_t HOLD_MS = 2000;
    static constexpr uint32_t HOLD_RED_MS = 1000;
    static constexpr uint32_t HOLD_BATTERY_MS = 10000;    // a consumer that starts is not a fault
    static constexpr uint32_t HOLD_BATTERY_RED_MS = 5000;
    static constexpr uint32_t HOLD_CARD_MS = 10000;       // the card is looked for again by itself
    static constexpr uint32_t MESSAGE_MS = 10000;
    static constexpr uint32_t REGEN_UNKNOWN_MS = 60000;   // by then the ECU was asked about it many times

    void update(const TelltaleInput &in);
    TellColor color(Telltale which) const { return lights_[static_cast<uint8_t>(which)].shown; }
    const TellMessage &message() const { return message_; }
    // The user has read it. The light stays; only another episode, or a worse one, speaks again.
    void dismiss();

private:
    struct Light {
        TellColor shown = TellColor::Off, wanted = TellColor::Off;
        uint32_t wantedMs = 0, shownMs = 0;
        bool read = false;
    };
    TellColor wanted(Telltale which, const TelltaleInput &in) const;
    Light lights_[TELLTALE_COUNT];
    // Closed by the driver. It stays so over a silence of the ECU, until this regeneration ends.
    bool regenRead_ = false;
    uint32_t regenSeenMs_ = 0;
    bool regenEnded_ = false;
    uint32_t regenEndedMs_ = 0;
    TellMessage message_;
};
