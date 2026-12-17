#include "data_mode.h"

DataMode DataModeChooser::next(const DataModeInput &in) const {
    if (in.listening) return DataMode::Listening;
    if (in.ecuOnline) return DataMode::Live;
    if (mode_ == DataMode::Listening) return DataMode::Waiting;
    if (mode_ == DataMode::Waiting && in.nowMs - waitingSinceMs_ < WAIT_MS) return DataMode::Waiting;
    return in.tourWanted && !in.otherTester ? DataMode::Tour : DataMode::LastValues;
}

bool DataModeChooser::update(const DataModeInput &in) {
    const DataMode before = mode_;
    mode_ = next(in);
    if (mode_ == before) {
        if (lost_ && in.nowMs - lostAtMs_ >= JUST_LOST_MS) lost_ = false; // before the clock wraps
        return false;
    }
    if (mode_ == DataMode::Waiting) waitingSinceMs_ = in.nowMs;
    if (before == DataMode::Live) lostAtMs_ = in.nowMs;
    lost_ = before == DataMode::Live ? mode_ == DataMode::LastValues : lost_ && mode_ != DataMode::Live && mode_ != DataMode::Listening;
    return true;
}

bool DataModeChooser::canTour(const DataModeInput &in) const {
    return mode_ == DataMode::LastValues && !in.otherTester;
}
