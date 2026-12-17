"""The state of the engine from one capture: what was measured at idle, while warming up and under load.

It shows only what was measured. It never says "broken": the values asked for by the ECU are not
read, and this ECU does not announce the injected quantity or the injector corrections. The figures
are good for comparing similar drives. Used by live.py; shown by the live page and by the report.
"""
import statistics as st

from i18n import number, tr

COLD = 50           # a "cold" start: coolant below this


def line_fit(points):
    """Slope, value at zero and how well the points fit a line (0...1)."""
    n = len(points)
    mx, my = sum(a for a, _ in points) / n, sum(b for _, b in points) / n
    sx, sy = sum((a - mx) ** 2 for a, _ in points), sum((b - my) ** 2 for _, b in points)
    if not sx or not sy:
        return None
    k = sum((a - mx) * (b - my) for a, b in points)
    return k / sx, my - k / sx * mx, k * k / (sx * sy)


class EngineState:
    def __init__(self, model):
        self.m = model
        self.idle, self._window, self._n = [], [], None           # (mean, variation) over 10 s
        self.rail_idle, self.rail_max = [], None
        self.lambda_min = self.boost_max = None
        self.first, self.at80, self.highest = {}, {}, {}          # coolant, oil
        self.volts, self.volts_min = [0, 0.0], None
        self.dpf, self.soot = [], {}                              # (air, pressure); key -> (km, g) at the start
        self.intercooler = [0, 0.0]

    def value(self, key, v, t):
        m = self.m
        rpm, km = m.v("rpm", 2), m.v("speed", 2)
        running = m.running and rpm is not None and t - m.running_since > 10
        idling = running and km == 0 and 650 < rpm < 1150
        if key == "rpm":
            self._idle_window(v, int(t // 10), idling)
        elif key == "rail" and running:
            if idling:
                self.rail_idle.append(v)
            if self.rail_max is None or v > self.rail_max[0]:
                self.rail_max = (v, rpm)
        elif key == "lambda" and running and (m.v("load", 3) or 0) > 60 and rpm > 1200:
            self.lambda_min = v if self.lambda_min is None else min(v, self.lambda_min)
        elif key == "boost" and running and (self.boost_max is None or v > self.boost_max[0]):
            self.boost_max = (v, rpm)
        elif key in ("coolant", "oil"):
            self.first.setdefault(key, (v, t))
            self.highest[key] = max(v, self.highest.get(key, v))
            if v >= 80:
                self.at80.setdefault(key, t)
        elif key == "volts":
            self.volts_min = v if self.volts_min is None else min(v, self.volts_min)
            if running:
                self.volts = [self.volts[0] + 1, self.volts[1] + v]
        elif key == "dpf_raw" and running and not m.regen:
            air = m.v("air", 4)
            if air is not None:
                self.dpf.append((air, v))
        elif key in ("soot", "soot_m"):
            if m.regen:
                self.soot.clear()                                 # measured again after the regeneration
            else:
                self.soot.setdefault(key, (m.km, v))
        elif key == "intercooler" and running and km and km > 30:
            self.intercooler = [self.intercooler[0] + 1, self.intercooler[1] + v]

    def _idle_window(self, rpm, n, idling):
        if n != self._n or not idling:
            if len(self._window) >= 20 and n != self._n:
                self.idle.append((st.mean(self._window), st.pstdev(self._window)))
            self._window, self._n = [], n
        if idling:
            self._window.append(rpm)

    # -------------------------------------------------------------- summary

    def summary(self):
        """[(part, result, good to know)] in the current language, only what has enough readings."""
        parts = (self._idle, self._rail, self._mixture, self._boost, self._cooling, self._oil, self._charging,
                 self._dpf_flow, self._soot_measured, self._soot_calculated, self._intercooler, self._consumption)
        return [row for row in (part() for part in parts) if row]

    def _idle(self):
        if self.idle:
            return (tr("Idle"), tr("{rpm} rpm, variation {var} rpm", rpm=number(st.median(a for a, _ in self.idle)),
                                   var=number(st.median(b for _, b in self.idle))),
                    tr("{n} windows of 10 s. The ECU corrects by itself, so a good idle does not prove good injectors.",
                       n=len(self.idle)))

    def _rail(self):
        if self.rail_max:
            start = tr("on average {bar} bar at idle, ", bar=number(st.mean(self.rail_idle))) if len(self.rail_idle) >= 5 else ""
            return (tr("Rail pressure"), start + self._highest(self.rail_max, 0), tr("The pressure asked for by the ECU is not read."))

    @staticmethod
    def _highest(value, decimals):
        return tr("maximum {bar} bar at {rpm} rpm", bar=number(value[0], decimals), rpm=number(value[1]))

    def _mixture(self):
        if self.lambda_min is not None:
            return (tr("Mixture under load"), tr("minimum lambda {v}", v=number(self.lambda_min, 2)), tr("Above 1 some air is left unused."))

    def _boost(self):
        if self.boost_max and self.boost_max[0] > 0.3:
            return (tr("Turbo"), self._highest(self.boost_max, 2), tr("The pressure asked for is not read."))

    def _cooling(self):
        return self._warming("coolant", tr("Cooling"))

    def _oil(self):
        return self._warming("oil", tr("Oil"))

    def _warming(self, key, name):
        if key in self.first:
            v0, t0 = self.first[key]
            start = ""
            if v0 < COLD and key in self.at80:
                start = tr("80 C after {min} min from the start of the capture, ", min=round((self.at80[key] - t0) / 60))
            return (name, start + tr("maximum {c} C", c=number(self.highest[key])), tr("At the start: {c} C.", c=number(v0)))

    def _charging(self):
        if self.volts[0] >= 5:
            return (tr("Charging"), tr("{v} V with the engine running", v=number(self.volts[1] / self.volts[0], 1)),
                    tr("The lowest reading: {v} V. Starting is short, so the real minimum may be lower.", v=number(self.volts_min, 1)))

    def _dpf_flow(self):
        fit = line_fit(self.dpf) if len(self.dpf) >= 20 else None
        if fit and fit[2] >= 0.5:
            return (tr("DPF filter, flow"), tr("{hpa} hPa for every g/s of air", hpa=number(fit[0], 2)),
                    tr("{n} readings, without those during regeneration. If it grows from one drive to the next, the filter is loading.",
                       n=len(self.dpf)))

    def _soot_measured(self):
        return self._soot_gain("soot_m", tr("Soot, measured"))

    def _soot_calculated(self):
        return self._soot_gain("soot", tr("Soot, calculated"))

    def _soot_gain(self, key, name):
        m = self.m
        if key in self.soot and m.km - self.soot[key][0] >= 5 and not m.regen:
            km0, g0 = self.soot[key]
            gain = m.v(key) - g0
            return (name, tr("{g} g in {km} km", g=("-" if gain < 0 else "+") + number(abs(gain), 2), km=number(m.km - km0, 1)),
                    tr("{g} g now.", g=number(m.v(key), 1)))

    def _intercooler(self):
        if self.intercooler[0] >= 5:
            outside = self.m.v("outside")
            return (tr("Air after the intercooler"), tr("on average {c} C while driving", c=number(self.intercooler[1] / self.intercooler[0])),
                    tr("Outside: {c} C. The place of the sensor is not confirmed.", c=number(outside) if outside is not None else "?"))

    def _consumption(self):
        m = self.m
        if m.km >= 1 and m.litres > 0:
            return (tr("Estimated consumption"), tr("{v} l/100 km", v=number(m.litres / m.km * 100, 1)),
                    tr("From air and lambda, not compared with the car's display."))
