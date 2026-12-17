"""Names and constants of the diagnostic protocols: services, refusals, sessions, OBD values."""
from i18n import tr

SERVICES = {
    0x01: "OBD current values", 0x02: "OBD freeze frame", 0x03: "OBD trouble codes", 0x04: "OBD clear codes",
    0x07: "OBD pending codes", 0x09: "OBD vehicle data", 0x0A: "OBD permanent codes",
    0x10: "Session", 0x11: "ECU reset", 0x14: "Clear codes", 0x19: "Read codes", 0x22: "Read DID",
    0x23: "Read memory", 0x24: "DID scaling", 0x27: "Security access", 0x28: "Communication control",
    0x29: "Authentication", 0x2A: "Periodic read", 0x2C: "Dynamic DID", 0x2E: "Write DID", 0x2F: "Output control",
    0x31: "Routine", 0x34: "Download request", 0x35: "Upload request", 0x36: "Transfer", 0x37: "End of transfer",
    0x3D: "Write memory", 0x3E: "Tester present", 0x83: "Timing parameters", 0x85: "DTC control",
    0x86: "Response on event",
}
REFUSALS = {
    0x10: "general refusal", 0x11: "unknown service", 0x12: "unknown subfunction", 0x13: "wrong length",
    0x14: "answer too long", 0x21: "busy, repeat", 0x22: "conditions not met", 0x24: "wrong order",
    0x25: "a component does not answer", 0x31: "DID or value out of range", 0x33: "security access needed",
    0x35: "wrong key", 0x36: "too many attempts", 0x37: "a delay is required", 0x72: "programming error",
    0x78: "answer pending", 0x7E: "subfunction not available in this session",
    0x7F: "service not available in this session",
}
SESSIONS = {1: "default", 2: "programming", 3: "extended", 4: "safety"}
TP20 = {0xA0: "channel parameters, request", 0xA1: "channel parameters, answer", 0xA3: "channel test",
        0xA4: "break", 0xA8: "disconnect"}
SOURCES = {"T": "board", "R": "other tester"}           # who asked

SECRET = {0x27, 0x67, 0x29, 0x69}                       # seed and key: never shown
WITH_SUBFUNCTION = {0x10, 0x11, 0x19, 0x27, 0x28, 0x29, 0x2C, 0x31, 0x3E, 0x83, 0x85, 0x86}
CAN_BE_SILENT = WITH_SUBFUNCTION - {0x27, 0x29}         # bit 80 = do not answer


def service_name(sid):
    """The name of a service, or an empty text."""
    return tr(SERVICES[sid]) if sid in SERVICES else ""


def service_text(sid):
    return service_name(sid) or tr("service {sid}", sid="%02X" % sid)


def refusal_text(code):
    return "%02X %s" % (code, tr(REFUSALS.get(code, "(unlisted code)")))


def session_name(session):
    """session: '?' or two hex digits."""
    if session == "?":
        return tr("unknown")
    n = int(session, 16)
    if n in SESSIONS:
        return "%s %s" % (session, tr(SESSIONS[n]))
    owner = tr("car maker") if 0x40 <= n <= 0x5F else tr("ECU supplier") if 0x60 <= n <= 0x7E else ""
    return (session + " " + owner).rstrip()


def source_name(direction):
    return tr(SOURCES[direction]) if direction in SOURCES else ""


# ------------------------------------------------------------------ OBD values

PID_LENGTH = {}          # bytes of data of the common PIDs
for _length, _pids in (
        (1, "04 05 06 07 08 09 0A 0B 0D 0E 0F 11 12 13 1C 1D 1E 2C 2D 2E 2F 30 33 45 46 47 48 49 4A 4B 4C 51 52 5A 5B 5C 5F 61 62"),
        (2, "02 03 0C 10 14 15 16 17 18 19 1A 1B 1F 21 22 23 31 32 3C 3D 3E 3F 42 43 44 4D 4E 53 54 55 56 57 58 59 5D 5E 63"),
        (4, "00 01 20 24 25 26 27 28 29 2A 2B 34 35 36 37 38 39 3A 3B 40 41 4F 50 60"), (5, "64")):
    for _pid in _pids.split():
        PID_LENGTH[int(_pid, 16)] = _length


def unsigned(data):
    return int.from_bytes(data, "big")


PID_VALUES = {   # PID: (name, unit, formula) - SAE J1979
    0x04: ("engine load", "%", lambda d: d[0] * 100 / 255), 0x05: ("coolant temperature", "C", lambda d: d[0] - 40),
    0x0B: ("intake pressure", "kPa", lambda d: d[0]), 0x0C: ("engine speed", "rpm", lambda d: unsigned(d) / 4),
    0x0D: ("speed", "km/h", lambda d: d[0]), 0x0F: ("intake temperature", "C", lambda d: d[0] - 40),
    0x10: ("air flow", "g/s", lambda d: unsigned(d) / 100), 0x11: ("throttle", "%", lambda d: d[0] * 100 / 255),
    0x1F: ("time since start", "s", unsigned), 0x33: ("ambient pressure", "kPa", lambda d: d[0]),
    0x42: ("ECU voltage", "V", lambda d: unsigned(d) / 1000), 0x46: ("ambient temperature", "C", lambda d: d[0] - 40),
    0x49: ("pedal D", "%", lambda d: d[0] * 100 / 255), 0x5C: ("oil temperature", "C", lambda d: d[0] - 40),
}


def known_value(key):
    """(name, unit, formula, length) for '01:0C' or 'F40C'; otherwise None."""
    pid = None
    if key.startswith("01:"):
        pid = int(key[3:], 16)
    elif len(key) == 4 and key.startswith("F4"):
        pid = int(key[2:], 16)
    if pid not in PID_VALUES:
        return None
    name, unit, formula = PID_VALUES[pid]
    return tr(name), unit, formula, PID_LENGTH[pid]
