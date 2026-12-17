"""The values shown live: their names, the formulas, the gear.

Formulas and limits are those of the board's program (src/obd/tables.*, obd_extra.*,
gear_estimate.*, dpf_analysis.*).
"""

PEDAL_REST = 38             # 01 49 gives the raw position: 14.9 % with the foot lifted, on this car

# key: (name, unit, decimals)
VALUES = {
    "rpm": ("Engine speed", "rpm", 0), "speed": ("Speed", "km/h", 0), "gear": ("Computed gear", "", 0),
    "coolant": ("Coolant", "C", 0), "oil": ("Oil", "C", 0), "volts": ("Voltage at the ECU", "V", 1),
    "fuel_rate": ("Estimated consumption", "l/h", 1), "boost": ("Boost pressure", "bar", 2),
    "load": ("Load", "%", 0), "pedal": ("Pedal", "%", 0), "torque": ("Torque", "Nm", 0),
    "rail": ("Rail pressure", "bar", 0), "air": ("Air flow", "g/s", 1), "lambda": ("Lambda", "", 2),
    "outside": ("Outside air", "C", 0), "intake": ("Intake air", "C", 0), "intercooler": ("Air after the intercooler", "C", 0),
    "egr": ("Measured EGR", "%", 0),
    "soot": ("Calculated soot", "g", 2), "soot_m": ("Measured soot", "g", 2),
    "ash": ("Ash", "g", 1), "regen_km": ("Since regeneration", "km", 1),
    "dpf_raw": ("DPF pressure, as read", "hPa", 0), "near_regen": ("How near regeneration is", "%", 0),
    "egt1": ("EGT 1", "C", 0), "egt3": ("EGT 3", "C", 0), "egt4": ("EGT 4", "C", 0), "codes": ("Stored fault codes", "", 0),
    # Asked for by the board since V13.3, only for the log.
    "throttle_c": ("Commanded throttle", "%", 0), "throttle": ("Actual throttle", "%", 0), "lambda2": ("Lambda, sensor 2", "", 2),
    "coolant_2": ("Coolant, sensor 2", "C", 0), "run_time": ("Since engine start", "s", 0),
    "km_since_clear": ("Since codes were cleared", "km", 0), "warmups": ("Warm-ups since clearing", "", 0),
    "km_with_lamp": ("With the engine lamp on", "km", 0),
}


def _u16(d, i=0):
    return d[i] << 8 | d[i + 1]


def _s16(d, i=0):
    v = _u16(d, i)
    return v - 65536 if v & 0x8000 else v


def _percent(d):
    return d[0] * 100 / 255


def _celsius(d):
    return d[0] - 40


def _pedal(d):
    return min(100, max(0, (d[0] - PEDAL_REST) * 100 / (255 - PEDAL_REST)))


# id: (key, length of the data, formula)
PIDS = {
    0x01: ("codes", 4, lambda d: d[0] & 0x7F), 0x04: ("load", 1, _percent), 0x05: ("coolant", 1, _celsius),
    0x0B: ("map", 1, lambda d: d[0]), 0x0C: ("rpm", 2, lambda d: _u16(d) / 4), 0x0D: ("speed", 1, lambda d: d[0]),
    0x0F: ("intake", 1, _celsius), 0x10: ("air", 2, lambda d: _u16(d) / 100), 0x11: ("throttle", 1, _percent),
    0x24: ("lambda_raw", 4, _u16),      # the same lambda, from an ECU that has no 01 34
    0x1F: ("run_time", 2, _u16), 0x21: ("km_with_lamp", 2, _u16), 0x23: ("rail", 2, lambda d: _u16(d) / 10),
    0x30: ("warmups", 1, lambda d: d[0]), 0x31: ("km_since_clear", 2, _u16), 0x33: ("baro", 1, lambda d: d[0]),
    0x34: ("lambda_raw", 4, _u16), 0x35: ("lambda2_raw", 4, _u16), 0x42: ("volts", 2, lambda d: _u16(d) / 1000),
    0x46: ("outside", 1, _celsius), 0x49: ("pedal", 1, _pedal), 0x4C: ("throttle_c", 1, _percent),
    0x4F: ("lambda_scale", 4, lambda d: d[0] or 2), 0x62: ("torque_pct", 1, lambda d: d[0] - 125),
    0x63: ("torque_ref", 2, _u16),
}
DIDS = {
    0x114F: ("soot", 2, lambda d: _u16(d) / 100), 0x114E: ("soot_m", 2, lambda d: _s16(d) / 100),
    0x178C: ("ash", 2, lambda d: _u16(d) / 10), 0x1156: ("regen_km", 4, lambda d: int.from_bytes(d, "big") / 1000),
    0x14F5: ("dpf_raw", 2, _s16), 0x10F9: ("egt4", 2, lambda d: _u16(d) / 10 - 273.1),
    0x11B2: ("egt3", 2, lambda d: _u16(d) / 10 - 273.1), 0x11BE: ("oil", 2, lambda d: _u16(d) / 10 - 273.1),
}


def _several(pid, d):
    """PIDs whose first byte says which of their values are supported."""
    n, r = len(d), {}
    if pid == 0x78 and n == 9:
        for key, bit, i in (("egt1", 0, 1), ("egt3", 2, 5), ("egt4", 3, 7)):
            if d[0] >> bit & 1:
                r[key] = _u16(d, i) / 10 - 40
    elif pid == 0x69 and n == 7 and d[0] & 2:
        r["egr"] = d[2] * 100 / 255
    elif pid == 0x67 and n == 3 and d[0] & 2:
        r["coolant_2"] = d[2] - 40
    elif pid == 0x77 and n == 5 and d[0] & 1:
        r["intercooler"] = d[1] - 40
    elif pid == 0x8B and n == 7:
        if d[0] & 1:
            r["regen"] = d[1] & 1
        if d[0] & 16:
            r["near_regen"] = d[2] * 100 / 255
    return r


def decode(sid, id_, d):
    """The data bytes of an answer -> {key: value}. Another length than the known one = nothing."""
    known = {0x41: PIDS, 0x62: DIDS}.get(sid, {}).get(id_)
    if known:
        key, length, formula = known
        return {key: formula(d)} if len(d) == length else {}
    return _several(id_, d) if sid == 0x41 else {}


# Gearbox 02Q, 1.955 m per turn of the wheel; the same constants as in gear_estimate.h
RATIOS = [r * a * 1000 / (60 * 1.955) for r, a in
          ((3.77, 3.45), (1.96, 3.45), (1.26, 3.45), (0.87, 3.45), (0.86, 2.76), (0.72, 2.76))]


# The 7-speed DSG with dry clutches, as measured on the road (gear_estimate.h)
AUTOMATIC_RATIOS = [r * f for r, f in ((3.5, 41.4), (2.087, 41.4), (1.343, 41.4), (0.933, 41.4), (0.974, 29.4), (0.778, 29.4), (0.653, 29.4))]


class Gears:
    """The gear, from engine speed and road speed: three pairs in a row with the same ratio; otherwise 0."""

    def __init__(self):
        self.measured = {}                  # gear -> [number, sum of the ratio]
        self.ratios = RATIOS
        self.forget()

    def forget(self):
        self.rpm = self.speed = None        # (value, t)
        self.candidate = self.in_a_row = self.shown = 0

    def automatic(self):
        """The computer of an automatic gearbox has answered."""
        if self.ratios is not AUTOMATIC_RATIOS:
            self.ratios, self.measured = AUTOMATIC_RATIOS, {}
            self.forget()

    def _match(self, rpm, km):
        if km < 8 or rpm < 950:
            return 0
        ratio = rpm / (km + 0.25)
        error, i = min((abs(ratio / r - 1), i) for i, r in enumerate(self.ratios, 1))
        return i if error <= min(0.065 + 0.5 / km, 0.08 if i >= 4 else 0.13) else 0

    def engine_speed(self, v, t):
        """-> the gear, or None when there is no new pair."""
        before, self.rpm = self.rpm, (v, t)
        if not before or not self.speed:
            return None
        km, at = self.speed
        if not before[1] <= at <= t or t - before[1] > 0.8:
            return None
        self.speed = None
        # The engine speed at the moment when the road speed was read, between the two readings around it.
        rpm = before[0] + (v - before[0]) * ((at - before[1]) / (t - before[1]) if t > before[1] else 0)
        found = self._match(rpm, km)
        self.in_a_row = self.in_a_row + 1 if found == self.candidate else 1
        self.candidate = found
        self.shown = found if self.in_a_row >= 3 else 0
        if self.shown:
            m = self.measured.setdefault(found, [0, 0.0])
            m[0] += 1
            m[1] += rpm / (km + 0.25)
        return self.shown
