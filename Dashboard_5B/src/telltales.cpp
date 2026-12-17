#include "telltales.h"

#include "config.h"

namespace {

TellColor limitColor(DpfLimit limit) {
    switch (limit) {
        case DpfLimit::Amber:
        case DpfLimit::Suspect: return TellColor::Yellow;
        case DpfLimit::Orange: return TellColor::Orange;
        case DpfLimit::Red: return TellColor::Red;
        default: return TellColor::Off;
    }
}

uint32_t holdMs(Telltale which, TellColor color) {
    const bool red = color == TellColor::Red;
    switch (which) {
        case Telltale::Dpf:
        case Telltale::Regen: return 0; // the verdict has its own delay
        case Telltale::Battery:
            return red ? Telltales::HOLD_BATTERY_RED_MS :
                   color == TellColor::Off ? Telltales::HOLD_MS : Telltales::HOLD_BATTERY_MS;
        case Telltale::Card: return color == TellColor::Off ? Telltales::HOLD_MS : Telltales::HOLD_CARD_MS;
        default: return red ? Telltales::HOLD_RED_MS : Telltales::HOLD_MS;
    }
}

const char *textOf(Telltale which, TellColor color, const TelltaleInput &in) {
    const bool red = color == TellColor::Red;
    switch (which) {
        case Telltale::Engine: return "The engine has stored errors: read them with VCDS";
        case Telltale::Dpf: return in.dpfReason;
        case Telltale::Regen: return "Regeneration running - keep the engine on";
        case Telltale::Coolant:
            return red ? "Engine overheated: stop safely" : "Coolant too hot: reduce the engine load";
        case Telltale::Egt: return red ? "Exhaust too hot: reduce the engine load" : "Exhaust: see the EGT page";
        case Telltale::Battery:
            return red ? "The battery is not charging: check the alternator" : "Low voltage with the engine running";
        case Telltale::Card:
            return in.card == TellCard::Missing ? "No card: the log is not written" :
                   in.card == TellCard::Full ? "Card full: the log has stopped" :
                   "Card error: the log is not written";
        default: return "";
    }
}

} // namespace

TellColor Telltales::wanted(Telltale which, const TelltaleInput &in) const {
    switch (which) {
        case Telltale::Engine: return in.hasErrors && in.errors >= 1.0f ? TellColor::Yellow : TellColor::Off;
        case Telltale::Dpf:
            return in.dpf == DpfLevel::Critical ? TellColor::Red : in.dpf == DpfLevel::RegenNeeded ? TellColor::Orange :
                   in.dpf == DpfLevel::Attention ? TellColor::Yellow : TellColor::Off;
        case Telltale::Regen: return in.regenerating ? TellColor::Blue : TellColor::Off;
        case Telltale::Coolant:
            return !in.hasCoolant ? TellColor::Off : in.coolantC >= COOLANT_RED_C ? TellColor::Red :
                   in.coolantC >= COOLANT_YELLOW_C ? TellColor::Yellow :
                   in.coolantC < COOLANT_COLD_C ? TellColor::Blue : TellColor::Off;
        case Telltale::Egt: {
            TellColor worst = TellColor::Off;
            for (DpfLimit limit : in.egt)
                if (limitColor(limit) > worst) worst = limitColor(limit);
            return worst;
        }
        case Telltale::Battery:
            if (!in.hasBattery || !in.hasRpm || in.rpm < ENGINE_RUNNING_RPM) return TellColor::Off;
            return in.batteryV < BATTERY_RED_V ? TellColor::Red :
                   in.batteryV < BATTERY_YELLOW_V ? TellColor::Yellow : TellColor::Off;
        case Telltale::Card: return in.card == TellCard::Ok ? TellColor::Off : TellColor::Yellow;
        default: return TellColor::Off;
    }
}

void Telltales::update(const TelltaleInput &in) {
    if (!in.live) {
        for (Light &light : lights_) light = Light();
        regenEnded_ = false;
        message_ = TellMessage();
        return;
    }
    // After a silence it takes some seconds until the ECU says again that it regenerates.
    if (in.regenerating) regenSeenMs_ = in.nowMs;
    else if (in.nowMs - regenSeenMs_ >= REGEN_UNKNOWN_MS) regenRead_ = false;
    const bool standing = in.hasSpeed && in.speed < 1.0f;
    const bool engineRuns = in.hasRpm && in.rpm >= ENGINE_RUNNING_RPM;
    TellMessage best;
    uint8_t bestRank = 0;
    if (regenEnded_ && in.nowMs - regenEndedMs_ >= MESSAGE_MS) regenEnded_ = false;
    for (uint8_t i = 0; i < TELLTALE_COUNT; ++i) {
        const Telltale which = static_cast<Telltale>(i);
        Light &light = lights_[i];
        const TellColor now = wanted(which, in);
        if (now != light.wanted) {
            light.wanted = now;
            light.wantedMs = in.nowMs;
        }
        if (light.shown != light.wanted && in.nowMs - light.wantedMs >= holdMs(which, light.wanted)) {
            // Only something new or worse speaks again.
            if (light.wanted > light.shown) {
                light.shownMs = in.nowMs;
                light.read = which == Telltale::Regen && regenRead_;
            }
            else if (light.shown == TellColor::Red) light.shownMs = in.nowMs - MESSAGE_MS;
            light.shown = light.wanted;
            if (which == Telltale::Regen) { // only a change of state comes here
                regenEnded_ = light.shown == TellColor::Off && engineRuns;
                regenEndedMs_ = in.nowMs;
                if (light.shown == TellColor::Off) regenRead_ = false; // seen to end
            }
        }
        const bool recent = in.nowMs - light.shownMs < MESSAGE_MS;
        uint8_t rank = 0;
        if (light.read) rank = 0;
        else if (light.shown == TellColor::Red) rank = 4;
        else if (which == Telltale::Regen && light.shown != TellColor::Off) rank = recent || standing ? 3 : 0;
        else if (light.shown == TellColor::Orange) rank = recent ? 2 : 0;
        else if (light.shown == TellColor::Yellow) rank = recent ? 1 : 0;
        if (rank <= bestRank) continue;
        bestRank = rank;
        best.source = which;
        best.color = light.shown;
        best.text = textOf(which, light.shown, in);
    }
    if (regenEnded_ && bestRank < 3) {
        best.source = Telltale::Regen;
        best.color = TellColor::Blue;
        best.text = "The regeneration has ended";
    }
    message_ = best;
}

void Telltales::dismiss() {
    if (message_.source == Telltale::Count) return;
    Light &light = lights_[static_cast<uint8_t>(message_.source)];
    if (light.shown == TellColor::Off) regenEnded_ = false; // the message about the end has no light
    else {
        light.read = true;
        if (message_.source == Telltale::Regen) regenRead_ = true;
    }
    message_ = TellMessage();
}
