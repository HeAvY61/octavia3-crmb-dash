#pragma once

#include <stddef.h>
#include <stdint.h>

#include "obd/budget.h"
#include "obd/vcds_listener.h"

/*
 * Active OBD-II client for the engine ECU (Skoda Octavia 3, CRMB / EDC17).
 *
 * Sends ONLY read requests: "Mode 01" to the functional address
 * 0x7DF, service 22 to 0x7E0 for a fixed list of identifiers,
 * and the confirmation (flow control) of the long replies to its own requests: 78, 7A, 7C
 * and, since V12.8, the ObdExtra values (69, 8B). It listens for replies from 0x7E8.
 *
 * V13.9, with setModuleReads(true): six more read-only requests, each one always the same
 * eight bytes (the table in obd/modules.cpp): 22 F1AD to 0x7E0 and 09 02 to 0x7DF, once, to
 * know which car this is; 22 202F to 0x714 (instrument cluster) only where the engine has no
 * oil temperature; 22 3816, 22 102B and 22 102C to 0x7E1 only where an automatic gearbox
 * answers. No session and no other service is ever sent to 0x714 or 0x7E1.
 *
 * With setExtendedSession(true), which Settings can turn off,
 * it also sends exactly three frames, only to 0x7E0: 02 10 03 (opens
 * the extended session), 02 3E 80 (keeps it alive) and 02 10 01
 * (closes it). There is no code for other sessions, security access,
 * writing, actuator commands, routines or clearing fault codes.
 *
 * Does not depend on Arduino: the time and the transmit function come from
 * outside, so the same logic is tested on a PC (tests/test_obd_client.cpp).
 */
enum class ObdSignal : uint8_t {
    Rpm,             // rpm
    Speed,           // km/h
    EngineLoad,      // %
    CoolantTemp,     // degrees C
    ManifoldPressure,// kPa, absolute
    IntakeAirTemp,   // degrees C
    AmbientPressure, // kPa
    EcuVoltage,      // V
    OilTemp,         // degrees C
    DtcCount,        // number of confirmed engine DTCs
    TorquePercent,   // % of the reference torque
    TorqueReference, // Nm
    // DPF page
    SootCalculated,    // g
    SootMeasured,      // g, can be negative
    AshVolume,         // l, no known identifier
    AshMass,           // g
    DpfPressure,       // hPa
    DpfPressureOffset, // hPa, no known identifier
    DpfDistance,       // km since the last regeneration
    RegenLock,         // raw code; 0 = regeneration allowed
    // EGT page
    Egt1,              // degrees C, before the turbo
    Egt3,              // degrees C, before the DPF
    Egt4,              // degrees C, after the DPF
    OilTempUds,        // degrees C, 22 11BE; only if the ECU does not offer 01 5C (V13)
    Count
};

// V12.8: Mode 01 values only for the log, kept as the bytes the ECU sent; their meaning is
// in src/obd_extra. Not ObdSignal values: they have no place on the screen and they must
// not slow the main values or move the old columns of the log.
enum class ObdExtra : uint8_t {
    AirFlow,       // 01 10
    RailPressure,  // 01 23
    AmbientTemp,   // 01 46
    Pedal,         // 01 49
    Egr,           // 01 69, several frames
    ChargeAir,     // 01 77
    Aftertreatment,// 01 8B, several frames: regeneration status
    Lambda,        // 01 34, V12.9: for the estimated consumption
    LambdaScale,   // 01 4F: the largest lambda, the scale of 01 34
    // V13.3, the study values: only in the log and on the PC, see setStudy().
    ThrottleAsked, // 01 4C
    Throttle,      // 01 11
    Lambda2,       // 01 35
    RunTime,       // 01 1F, seconds since the engine started
    ClearedKm,     // 01 31, km since the fault codes were cleared
    ClearedWarmUps,// 01 30
    WarningKm,     // 01 21, km with the engine light on
    Coolant2,      // 01 67
    LambdaVoltage, // 01 24, V13.7: only where the ECU has no 01 34
    Count
};
constexpr uint8_t OBD_EXTRA_COUNT = static_cast<uint8_t>(ObdExtra::Count);

// V13.9: who the car is, and what the engine ECU does not have. See obd/modules.h.
enum class ObdModule : uint8_t {
    EngineCode, // 22 F1AD at 7E0: the four letters of the engine
    Vin,        // 09 02 at 7DF: 17 characters
    ClusterOil, // 22 202F at 714, the instrument cluster: oil temperature, one byte
    Gear,       // 22 3816 at 7E1, the automatic gearbox: one byte
    Clutch1,    // 22 102B at 7E1: temperature, one byte
    Clutch2,    // 22 102C at 7E1
    Count
};
constexpr uint8_t OBD_MODULE_COUNT = static_cast<uint8_t>(ObdModule::Count);

struct ObdModuleData {
    uint8_t data[17] = {}; // as received, after the identifier
    uint8_t length = 0;
};

struct ObdExtraData {
    uint8_t data[18] = {}; // after "41 PID"; the longest answer that the client accepts
    uint8_t length = 0;
};

// State of a signal. Tells "not known yet" apart from "the ECU does not offer it".
enum class ObdState : uint8_t {
    Waiting,      // not obtained yet, or expired
    Value,        // current value
    NoIdentifier, // no identifier is known for this parameter
    Unsupported,  // the ECU refused all the known variants
    NeedsSession, // the ECU requires a diagnostic session that is not open
    NoReply       // the ECU replied to no variant or sends only implausible values
};

// The extended session, for the Status page.
enum class ObdSession : uint8_t {
    Off,        // turned off in settings
    Waiting,    // waiting for the ECU, for the engine to run or for the reply to the request
    Open,
    Refused,    // the reason is in sessionNrc()
    OtherTester // another tester is using the bus; our session is lost
};

struct ObdReading {
    float value = 0;
    ObdState state = ObdState::Waiting;
    // true: standard SAE J1979 PID. false: VAG identifier, not compared with VCDS.
    bool standard = false;
};

// V13: bits for setWishes().
constexpr uint8_t OBD_WISH_CONSUMPTION = 1; // air flow, lambda, engine load
constexpr uint8_t OBD_WISH_BOOST = 2;
constexpr uint8_t OBD_WISH_EGT4 = 4;
constexpr uint8_t OBD_WISH_EGT3 = 8;
constexpr uint8_t OBD_WISH_EGT1 = 16;
constexpr uint8_t OBD_WISH_PRESSURE = 32; // DPF

// The parameters of the DPF and EGT pages are asked often only while the page is
// shown; rarely, for the log and the regeneration, see setBackground(). Car: the
// "Masina" page. It asks the same parameters as the DPF page (the verdict must be
// the same) plus the intake pressure, for the boost, but only at a fixed interval,
// so that rpm and speed stay frequent. Car stays the last value: it indexes rounds_.
enum class ObdFocus : uint8_t { None, Dpf, Egt, Car };

class ObdClient {
public:
    using SendFunction = bool (*)(uint32_t id, const uint8_t *data, uint8_t length);
    using LogFunction = void (*)(const char *line);

    static constexpr uint32_t SIGNAL_TIMEOUT_MS = 3000;

    void begin(SendFunction send, uint32_t nowMs);
    void onFrame(uint32_t id, bool extended, const uint8_t *data, uint8_t length, uint32_t nowMs);
    void poll(uint32_t nowMs);

    // True only if the ECU gave a valid reply in the last 3 s. Background
    // traffic (for example 17F00010) does not count as a signal.
    bool isOnline(uint32_t nowMs) const;
    // Another tester (VCDS) is using the bus; the client only listens.
    bool otherTesterActive(uint32_t nowMs) const;
    // false if the ECU does not offer the signal or the value is too old.
    bool value(ObdSignal signal, uint32_t nowMs, float &result) const;
    // The same, with the moment of reception: for calculations from two signals.
    bool sample(ObdSignal signal, uint32_t nowMs, float &result, uint32_t &atMs) const;
    // The same, with the reason why the value is missing.
    ObdReading reading(ObdSignal signal, uint32_t nowMs) const;
    // Source of the value, for example "22 2609" or "01 7A"; "-" if
    // there is none. The text is constant (neither freed nor modified).
    const char *source(ObdSignal signal) const;
    // Called from the LVGL task; read in poll() from loop().
    void setFocus(ObdFocus focus) { focus_ = focus; }
    // With background reading, the DPF and EGT parameters that the open page does not request
    // are read rarely (one request every ~2 s in total) and expire after 60 s instead of
    // 15 s. The signals of the open page stay at 15 s. Off by default. Called from any task.
    void setBackground(bool enabled) { background_ = enabled; }
    // Off by default. Called from any task: it only stores the wish, and the frames are
    // sent from poll(). When turned off, a session opened by us is closed with 10 01.
    void setExtendedSession(bool enabled) { sessionWanted_ = enabled; }
    ObdSession session(uint32_t nowMs) const;
    // For the listening mode. Nothing of ours is under way: no request waiting for its
    // answer and no session that the ECU may still hold for us.
    bool quiet() const { return !pending_ && !sessionOpen_ && !sessionUnsure_ && !sessionClosing_; }
    // After a time without poll() (listening mode): forgets requests and session from
    // before. Sends nothing. From loop().
    void resume(uint32_t nowMs);
    // The refusal code. 0 for Refused: we closed it ourselves, because
    // in the session the ECU no longer replied to the ordinary requests.
    uint8_t sessionNrc() const { return sessionNrc_; }
    // Receives one log line at a time, without a line ending. Optional.
    void setLog(LogFunction log) {
        log_ = log;
        vcds_.setLog(log);
    }

    bool zeroRpm(uint32_t nowMs) const; // the ECU reported 0 rpm in the last 3 s

    // Last answer to 22 14F5, raw. false: too old. Like the other DPF values: 15 s on the
    // pages that ask for it, 60 s when it is read only in the background.
    static constexpr uint32_t RAW_TIMEOUT_MS = 15000;
    bool rawPressure(uint32_t nowMs, int16_t &raw, uint32_t &atMs) const;
    // The rpm when that answer came. false: not known then.
    bool rawPressureRpm(float &rpm) const;

    // Off by default. One of the ObdExtra values each second; 01 8B every fourth time. Only
    // those that the ECU announces. From any task; extra() only from loop().
    static constexpr uint32_t EXTRA_TIMEOUT_MS = 30000;
    // When that answer came; only after extra() returned true.
    // V13.7: a computer of an automatic gearbox has answered (7E9) since the start of the board.
    bool gearboxAnswers() const { return gearboxAnswers_; }
    uint32_t extraAtMs(ObdExtra which) const { return extraSamples_[static_cast<uint8_t>(which)].atMs; }
    void setExtras(bool enabled) { extras_ = enabled; }
    // V13.3, off by default: one more request each second, for the values that are only studied
    // later, from the log. Needs setExtras(). They stop by themselves while the requests go
    // slowly (a slow ECU or a busy board), so the values on the screen never wait for them.
    void setStudy(bool enabled) { study_ = enabled; }
    // V13: what is on the screen now (OBD_WISH_...) is asked more often, in the turns of the slow
    // values. The rpm and the speed keep their rhythm.
    void setWishes(uint8_t wishes) { wishes_ = wishes; }
    uint8_t wishes() const { return wishes_; }
    bool extra(ObdExtra which, uint32_t nowMs, ObdExtraData &result) const;

    // V13.9, off by default. From any task; the three calls below only from loop(), except
    // for the one-byte values, which may be read from anywhere.
    void setModuleReads(bool enabled) { modules_ = enabled; }
    // The last answer, as bytes. false: none, or older than maxAgeMs (0: any age).
    bool module(ObdModule which, uint32_t nowMs, uint32_t maxAgeMs, ObdModuleData &result) const;
    uint32_t moduleAtMs(ObdModule which) const { return moduleSamples_[static_cast<uint8_t>(which)].atMs; }
    // Waiting, Value, Unsupported (refused or unknown format) or NoReply.
    ObdState moduleState(ObdModule which) const;
    // The lists of PIDs 21-40 and 61-80, once the ECU has said all its lists.
    bool masks(uint8_t mask20[4], uint8_t mask60[4]) const;

    uint32_t requestCount() const { return requests_; }
    uint32_t responseCount() const { return responses_; }

private:
    static constexpr uint8_t MASK_COUNT = 5; // PID 00, 20, 40, 60, 80
    static constexpr uint8_t NO_SOURCE = 0xFF;
    static constexpr uint8_t SLOW_PID_COUNT = 10;
    static constexpr uint8_t CANDIDATE_COUNT = 21; // the sources of the DPF and EGT pages
    static constexpr uint8_t FIRST_PAGE_SIGNAL = static_cast<uint8_t>(ObdSignal::SootCalculated);
    static constexpr uint8_t PAGE_SIGNAL_COUNT = static_cast<uint8_t>(ObdSignal::Count) - FIRST_PAGE_SIGNAL;
    static constexpr uint8_t LONG_CAPACITY = 20;     // useful bytes in a multi-frame reply

    enum class Failure : uint8_t { Timeout, Busy, Refused, Session, BadReply, Implausible };
    enum class Turn : uint8_t { Mask, Normal, ExtraRpm, Guard, Page, Rare, Boost, Extra, Wish, Study, Pressure, Module };

    struct Sample { volatile float value = 0; volatile uint32_t atMs = 0; volatile bool valid = false;
        volatile bool ecuDefault = false;     // the raw value the ECU sends when it has none
        volatile bool defaultStopped = false; // and the engine was stopped when it arrived
    };
    // The search for the source of a signal on the DPF and EGT pages. Written
    // only from loop(); the LVGL task reads only source and state, one byte each.
    struct Track {
        volatile uint8_t source = NO_SOURCE; // index in the source table
        volatile ObdState state = ObdState::Waiting;
        bool confirmed = false; // the source has also replied to a request of ours
        bool exhausted = false;
        bool session = false;
        bool refused = false;
        bool implausible = false; // a source replied, but only with implausible values
        uint8_t timeouts = 0;
        uint8_t busy = 0;
        uint16_t waitMs = 0;
        uint32_t waitFromMs = 0;
        uint32_t exhaustedMs = 0;
        uint8_t lateSource = NO_SOURCE; // it asked for time and we moved on
        uint32_t lateMs = 0;
    };
    struct Choice {
        uint8_t service = 0x01;
        uint16_t id = 0;
        Turn turn = Turn::Normal;
        uint8_t slowIndex = 0;
        uint8_t roundPos = 0;
        uint8_t wishStep = 0;
        uint32_t roundAsked = 0;
        uint8_t module = 0xFF; // index in obd::MODULES; 0xFF: an ordinary request
    };
    struct ModuleSample { ObdModuleData data; volatile uint32_t atMs = 0; volatile bool known = false;
        bool refused = false; // not asked again until the ECU has been silent
        bool asked = false;
        uint8_t failures = 0; // without an answer, in a row
        uint8_t logged = 0;   // the last result written
        uint32_t askedMs = 0;
    };
    struct ExtraSample { ObdExtraData data; uint32_t atMs = 0; bool known = false;
        uint8_t failures = 0; // in a row
        uint32_t restFromMs = 0, restMs = 0; // not asked for restMs after the last failure
        void rested() { failures = 0; restMs = 0; }
    };
    using Budget = obd::Budget;
    struct Round { uint8_t pos = 0; uint32_t asked = 0; }; // asked: one bit for each request

    // The extended session
    void noteRpm(float rpm, uint32_t nowMs);
    bool engineRunning(uint32_t nowMs) const;
    bool engineStopped(uint32_t nowMs) const;
    bool keepAlive(uint32_t nowMs);
    bool sessionTurn(uint32_t nowMs);
    void sessionReply(uint8_t type, uint32_t nowMs);
    void sessionFailed(uint8_t code, uint32_t nowMs);
    void sessionOpened(uint32_t nowMs);
    void sessionLost(const char *reason, uint32_t nowMs);
    bool sessionExpired(uint8_t service, uint16_t id, uint8_t code, uint32_t nowMs);
    void retryRefused();
    void logSession(const char *text, const char *detail, uint8_t code, uint32_t nowMs);

    // Polling
    bool supported(uint8_t pid) const;
    bool maskWanted() const;
    uint8_t nextSlow(uint8_t &slowIndex) const;
    uint8_t overduePid(uint32_t nowMs, uint8_t &slowIndex) const;
    Choice choose(uint32_t nowMs, ObdFocus focus, bool background) const;
    bool choosePage(uint32_t nowMs, ObdFocus focus, bool rare, Choice &choice) const;
    bool extraAllowed(uint8_t index, uint32_t nowMs) const;
    bool chooseExtra(uint32_t nowMs, Choice &choice) const;
    bool chooseStudy(uint32_t nowMs, Choice &choice) const;
    bool chooseFrom(const ObdExtra *order, uint8_t size, uint8_t from, Turn turn, uint32_t nowMs, Choice &choice) const;
    bool chooseWish(uint32_t nowMs, Choice &choice) const;
    void extraReply(uint8_t index, const uint8_t *payload, uint8_t length, uint32_t nowMs);
    void extraFailed(uint8_t index, Failure failure, uint32_t nowMs);
    void sent(const Choice &choice, ObdFocus focus, uint32_t nowMs);
    // V13.9: the reads of obd/modules.cpp
    bool modulePending() const { return pending_ && pendingModule_ != 0xFF; }
    bool moduleWanted(uint8_t index, uint32_t nowMs) const;
    bool chooseModule(uint32_t nowMs, Choice &choice) const;
    bool moduleFrame(uint32_t id, const uint8_t *data, uint8_t length, uint32_t nowMs);
    void moduleReply(uint8_t index, const uint8_t *payload, uint8_t length, uint32_t nowMs);
    void moduleFailed(Failure failure, uint8_t code, uint32_t nowMs);
    void resetModules();
    void requestFailed(Failure failure, uint32_t nowMs);
    void restartDiscovery();
    void updateMissing();

    // Receiving
    void alive(uint32_t nowMs);
    void modeReply(uint8_t pid, const uint8_t *payload, uint8_t length, uint32_t nowMs);
    void pageReply(uint8_t service, uint16_t id, const uint8_t *payload, uint8_t length, uint32_t nowMs);
    void negativeReply(uint8_t code, uint32_t nowMs);
    void firstFrame(const uint8_t *data, uint8_t length, uint32_t nowMs);
    void consecutiveFrame(const uint8_t *data, uint8_t length, uint32_t nowMs);

    // Choosing the source
    Track &track(ObdSignal signal) { return tracks_[static_cast<uint8_t>(signal) - FIRST_PAGE_SIGNAL]; }
    const Track &track(ObdSignal signal) const { return tracks_[static_cast<uint8_t>(signal) - FIRST_PAGE_SIGNAL]; }
    uint8_t activeCandidate(ObdSignal signal) const;
    bool badValue(uint8_t index, uint32_t nowMs);
    void dropCandidate(uint8_t index, Failure failure, bool forGood);
    void refreshTracks(uint32_t nowMs);
    void resetTracks();

    // The log
    void logReply(uint8_t service, uint16_t id, const uint8_t *payload, uint8_t length, uint32_t nowMs);
    void logFailure(uint8_t service, uint16_t id, uint8_t code, uint32_t nowMs);
    void logMasks();

    SendFunction send_ = nullptr;
    LogFunction log_ = nullptr;
    volatile ObdFocus focus_ = ObdFocus::None;
    volatile bool background_ = false;
    Sample samples_[static_cast<size_t>(ObdSignal::Count)];
    uint8_t masks_[MASK_COUNT][4] = {};
    uint8_t maskStep_ = 0;      // first mask not read yet; MASK_COUNT = discovery finished
    uint8_t maskRetries_ = 0;   // failed attempts, limited to MASK_LOST_RETRIES
    uint32_t lastMaskMs_ = 0;
    volatile uint32_t missing_ = 0; // unannounced Mode 01 signals, one bit each
    bool pending_ = false;
    bool pendingWait_ = false;  // the ECU asked for time (NRC 78)
    uint8_t pendingService_ = 0;
    uint16_t pendingId_ = 0;
    uint8_t pendingModule_ = 0xFF; // the pending request is a read of obd/modules.cpp
    uint8_t modulePos_ = 0;        // the next one to look at
    volatile bool modules_ = false;
    ModuleSample moduleSamples_[OBD_MODULE_COUNT];
    bool everSent_ = false;
    uint32_t lastSendMs_ = 0;
    volatile bool everOnline_ = false;
    volatile bool gearboxAnswers_ = false;
    volatile uint32_t lastResponseMs_ = 0;
    volatile bool testerSeen_ = false;
    volatile uint32_t lastTesterMs_ = 0;
    bool wasOnline_ = false;
    uint32_t searchStartedMs_ = 0;
    uint8_t slot_ = 0;
    uint8_t slowIndex_ = 0;
    uint32_t requests_ = 0;
    uint32_t responses_ = 0;

    // The DPF and EGT pages
    Track tracks_[PAGE_SIGNAL_COUNT];
    uint32_t failed_ = 0;       // one bit for each source
    uint32_t banned_ = 0;       // reply with a wrong format
    Budget bad_[CANDIDATE_COUNT]; // consecutive replies without a good value
    bool pageTurn_ = false;     // the page's turn, between two ordinary requests
    bool guardUsed_ = false;
    bool rawAsked_ = false;
    uint32_t rawAskedMs_ = 0;
    bool rawLogged_ = false;
    uint8_t rawFailureLogged_ = 0; // the last reason written; the same one again is not
    volatile int16_t rawValue_ = 0;
    volatile uint32_t rawAtMs_ = 0;
    volatile bool rawKnown_ = false;
    volatile float rawRpm_ = 0;
    volatile bool rawRpmKnown_ = false;
    volatile bool extras_ = false;
    volatile uint8_t wishes_ = 0;
    uint8_t wishStep_ = 0;      // in WISHES
    uint8_t wishTurns_ = 0;     // used since the last slow value
    ExtraSample extraSamples_[OBD_EXTRA_COUNT];
    uint8_t extraPos_ = 0;      // in EXTRA_ORDER
    uint32_t extraMs_ = 0;      // last request
    volatile bool study_ = false;
    uint8_t studyPos_ = 0;      // in STUDY_ORDER
    uint32_t studyMs_ = 0;
    bool quick_ = false;        // the last PACE_REQUESTS were sent fast enough for the study values
    uint32_t paceMs_ = 0;       // when they began
    uint8_t sinceRpm_ = 0;
    Round rounds_[4];           // one for each ObdFocus; None = the background read
    uint32_t carMs_ = 0;        // the last request of the Car page
    bool carBoost_ = false;     // the intake pressure comes next, then a DPF parameter
    uint32_t backgroundMs_ = 0; // the last background request
    uint32_t speedAskedMs_ = 0;
    uint32_t slowAskedMs_[SLOW_PID_COUNT] = {};

    // The extended session. Written only from loop(), except sessionWanted_.
    volatile bool sessionWanted_ = false;
    volatile bool sessionOpen_ = false;
    volatile uint8_t sessionNrc_ = 0;
    volatile bool sessionStale_ = false;   // the ECU has left it; we are waiting to reopen it
    volatile bool sessionHarmful_ = false; // the ordinary values were missing in the session
    bool sessionUnsure_ = false;  // a reply was lost: the ECU may be in the session
    bool sessionClosing_ = false; // we have started closing it; we see it through
    uint8_t sessionTries_ = 0;    // failed attempts to open it
    uint8_t closeTries_ = 0;
    uint8_t harmCount_ = 0;
    uint32_t sessionTriedMs_ = 0;
    uint32_t sessionOpenedMs_ = 0;
    uint32_t harmMs_ = 0;
    uint32_t keepAliveMs_ = 0;
    bool keepAlivePause_ = false; // the next request waits a little after 3E 80
    bool modeInSession_ = false;  // Mode 01 has replied since the opening
    uint8_t modeLost_ = 0;
    uint32_t failedOpen_ = 0;     // sources dropped while the session was open
    uint32_t answeredOpen_ = 0;   // sources that have replied since the opening
    bool sessionShort_ = false;   // it lasted only briefly
    uint8_t reopenLevel_ = 0;
    uint32_t reopenedFor_ = 0;    // sources for which the session has already been reopened
    // 22 14F5 has no row in the table of sources, but follows the same rules.
    bool rawRefused_ = false;     // not asked again for EXHAUSTED_RETRY_MS
    bool rawRefusedOpen_ = false; // refused in the extended session too
    bool rawConfirmed_ = false;
    uint8_t rawTimeouts_ = 0, rawBusy_ = 0;
    uint32_t rawRefusedMs_ = 0, rawWaitFromMs_ = 0, rawWaitMs_ = 0;
    bool rawAllowed(uint32_t nowMs) const;
    void rawFailed(Failure failure, uint32_t nowMs);
    bool rpmKnown_ = false;
    bool rpmRunning_ = false;
    uint32_t rpmSinceMs_ = 0;     // since when the engine has been continuously in this state
    uint32_t rpmAtMs_ = 0;
    const char *loggedSession_ = nullptr;
    uint8_t loggedSessionCode_ = 0;
    Budget sessionBudget_;

    // Receiving a multi-frame reply
    bool longActive_ = false;
    uint8_t longNext_ = 0;
    uint8_t longTotal_ = 0;
    uint8_t longHave_ = 0;
    uint32_t longAtMs_ = 0;
    uint8_t long_[LONG_CAPACITY] = {};

    // The log
    bool masksLogged_ = false;
    uint8_t loggedResult_[CANDIDATE_COUNT] = {};
    Budget pageBudget_;
    obd::VcdsListener vcds_;    // cannot transmit: it only gets the frames and the log
};
