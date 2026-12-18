"""The values and the events of a capture that is still being written.

Calculations only: it does not open the port and sends nothing. Used by follower.py (the live
page) and report.py (the state of the engine). Tests: tests/test_live.py.
"""
import csv
import os
from collections import deque

import can_format as cf
from decode import VALUES, Gears, decode
from engine_state import EngineState
from i18n import Number, Text

HISTORY = 4 * 3600          # points kept, at most one per second
SILENCE_S = 3               # without an answer from the ECU
SOOT_NEAR = 20              # measured; both regenerations seen started at 22 g
ASH_YELLOW, ASH_RED = 65, 80
COOLANT_WARM, COOLANT_HOT = 80, 110
VOLTS_LOW, VOLTS_HIGH = 12.8, 15.2

# The words of a comparison with the car's display, in both languages.
DASH = ("bord", "dash")
DASH_WORDS = {"mediu": "average", "ulei": "oil"}

LOSSES = (("twai_lost", "The board lost CAN frames"), ("sd_drop", "Lines for the card were lost"),
          ("usb_drop", "Lines for the PC were lost"))


def notes_path(capture):
    return os.path.splitext(capture)[0] + "_note.csv"


def read_notes(capture):
    """[(time, note)] from <capture>_note.csv, written by the live page. No file: an empty list."""
    try:
        with open(notes_path(capture), encoding="utf-8-sig", errors="replace", newline="") as f:
            r = [(cf.to_seconds(x[0].strip()), x[1].strip()) for x in csv.reader(f, delimiter=";") if len(x) > 1]
        return sorted(x for x in r if x[0] is not None)
    except OSError:
        return []


class Model:
    def __init__(self, notes=(), clock="PC"):
        """clock: where the time comes from. "PC": the SYNC lines; "board": its own clock, for a file
        from the card; "counter": seconds from the start, when the board's clock was not set."""
        self._clock = clock
        self._notes = deque(notes)          # written in the page; they enter at their time
        self.values, self.history = {}, {}  # key -> (value, absolute t); key -> deque((t, value))
        self.events = []                    # (t, kind, Text); kind: info, good, warn, bad
        self.frames = self.bad = self.lost = 0
        self.board, self.info = {}, {}      # the last STAT; START / INFO / MODE
        self.gears = Gears()
        self.refusals = {}                  # (service, code) -> how many
        self.last_answer = self.now = None
        self.connected = False
        self.running = self.regen = None
        self.running_since = 0
        self.regen_since = None             # (t, soot)
        self.km = self.litres = self.moving_s = 0.0
        self._port = self._sync = None
        self._offset = None                 # the computer's time minus the board's clock
        self._long, self._seq, self._t, self._boot = {}, None, None, None
        self._said, self._last_speed, self._last_rate = set(), None, None
        self._last_stat = None
        self.engine = EngineState(self)
        self.comparisons = []               # (t, what, the car, ours, difference in %)
        self._dash_zero = (0.0, 0.0)        # km and litres when the car's computer was reset

    # ---------------------------------------------------------------- input

    def line(self, raw):
        kind, x = cf.parse_line(raw)
        if kind == "BAD":
            self.bad += 1
        elif kind == "PC":
            self._pc_line(x)
        elif kind in ("F", "M"):
            self._record(kind, x)

    def _record(self, kind, x):
        boot = x.fields.get("boot") if kind == "M" else None
        if self._t is not None and (x.t + 1000000 < self._t or (boot and self._boot and boot != self._boot)):
            self._restart()
        elif self._seq is not None and x.seq > self._seq + 1:
            if self._port is None or (self._sync or 0) - self._port >= 4:
                self.lost += max(0, cf.first_seq(x) - self._seq - 1)
            if x.t - self._t > 1000000 and self._clock == "PC":
                self._offset = None         # old lines left in the board: the next SYNC gives the time
        self._boot = boot or self._boot
        self._seq, self._t = x.seq, x.t
        if self._offset is None and self._clock != "PC":
            self._own_clock(kind, x)
        if self._offset is None:
            return                          # the time is not known before the first SYNC line
        t = self._offset + x.t / 1e6
        self.now = max(self.now or t, t)
        while self._notes and self._notes[0][0] <= t:
            self.note(*self._notes.popleft())
        if kind == "F":
            self._frame(x, t)
        else:
            self._marker(x, t)
        self._check_silence(t)

    def _own_clock(self, kind, x):
        if self._clock == "counter":
            self._offset = (self.now or 0) - x.t / 1e6
        elif kind == "M" and x.fields.get("rtc_ok") == "1":
            t = cf.to_seconds(x.fields.get("rtc", ""))
            self._offset = None if t is None else t - x.t / 1e6

    def _pc_line(self, x):
        if x.time is None:
            return
        if x.kind == "SYNC" and x.text.startswith("t="):
            try:
                self._offset, self._sync = x.time - int(x.text[2:], 16) / 1e6, x.time
            except ValueError:
                self.bad += 1
        elif x.kind == "NOTE":
            self.note(x.time, x.text)
        elif x.kind == "PORT":
            self.connected = x.text == "open"
            self._port = x.time
            if not self.connected:
                self.say(x.time, "warn", Text("The USB link to the board was lost"))
        elif x.kind == "STOP":
            self.connected = False
            self.say(x.time, "info", Text("The capture stopped"))

    def _restart(self):
        if self.now:
            self.say(self.now, "warn", Text("The board restarted"))
        self._offset = self._last_stat = self._last_speed = self._last_rate = None
        self._long = {}
        self.gears.forget()

    def _marker(self, x, t):
        if x.name == "STAT":
            def count(fields, name):
                return int(fields[name]) if fields.get(name, "").isdigit() else 0
            before = self._last_stat
            for name, text in LOSSES:
                if before and count(x.fields, name) > count(before, name):
                    self.say_once(name, t, "warn", Text(text))
            self.board = self._last_stat = x.fields
        elif x.name == "REPEAT":
            self.frames += cf.repeated(x)
        elif x.name == "CAR":               # under their own names: the marker's "engine" is not the engine "off" of the board
            self.info = {**{k: v for k, v in self.info.items() if k not in cf.CAR_KEYS}, **cf.car_page(x.fields)}
        else:
            if x.name == "MODE" and self.info.get("mode") not in (None, x.fields.get("mode")):
                self.say(t, "info", Text("The board's mode: {mode}", mode=x.fields.get("mode", "?")))
            self.info.update(x.fields)

    def _frame(self, c, t):
        self.frames += 1
        d = c.data
        if c.ext or c.rtr or not d:
            return
        if c.dir == "R" and c.id in (0x7E0, 0x7DF):
            self.say_once("tester", t, "warn", Text("Another tester is asking on the bus; the board is silent while it sees it"))
        if c.id == 0x7E9 and c.dir == "R" and len(d) > 2 and 2 <= d[0] <= 7 and d[1] == 0x41:
            self.gears.automatic()
        if c.id != 0x7E8 or c.dir != "R" or c.masked:
            return
        self.last_answer = t
        kind = d[0] >> 4
        if kind == 0:
            self._answer(d[1:1 + d[0]], t)
        elif kind == 1 and len(d) == 8:
            self._long = {"length": (d[0] & 15) << 8 | d[1], "data": bytearray(d[2:]), "next": 1}
        elif kind == 2 and self._long:
            m = self._long
            if d[0] & 15 != m["next"]:
                self._long = {}
                return
            m["next"] = m["next"] + 1 & 15
            m["data"] += d[1:]
            if len(m["data"]) >= m["length"]:
                self._long = {}
                self._answer(bytes(m["data"][:m["length"]]), t)

    def _answer(self, p, t):
        if len(p) >= 3 and p[0] == 0x7F:
            if p[2] != 0x78:                # 78 = it will answer later
                self.refusals[(p[1], p[2])] = self.refusals.get((p[1], p[2]), 0) + 1
        elif len(p) >= 3 and p[0] == 0x41:
            self._take(decode(0x41, p[1], p[2:]), t)
        elif len(p) >= 4 and p[0] == 0x62:
            self._take(decode(0x62, p[1] << 8 | p[2], p[3:]), t)

    # --------------------------------------------------------------- values

    def v(self, key, max_age=None):
        x = self.values.get(key)
        return None if x is None or (max_age and self.now - x[1] > max_age) else x[0]

    def put(self, key, v, t):
        self.values[key] = (v, t)
        if key in VALUES:
            h = self.history.setdefault(key, deque(maxlen=HISTORY))
            if not h or t - h[-1][0] >= 1:
                h.append((t, v))
        self.engine.value(key, v, t)

    def _take(self, new, t):
        for key, v in new.items():
            old = self.v(key)
            self.put(key, v, t)
            follow = getattr(self, "_on_" + key, None)
            if follow:
                follow(v, old, t)

    def _on_rpm(self, v, old, t):
        gear = self.gears.engine_speed(v, t)
        if gear is not None:
            self.put("gear", gear, t)
            if gear:
                self.say_once("gear%d" % gear, t, "info", Text("Gear {n}, for the first time in this capture", n=gear))
        running = v >= 400
        if running != self.running:
            self._engine_changed(running, t)

    def _engine_changed(self, running, t):
        if self.running is not None:
            km = self.v("speed", 3) or 0
            if running:
                self.say(t, "info", Text("Engine started, after {s} s", s=round(t - self.running_since)))
            elif km >= 10:                  # Start-Stop stops the engine only when almost standing
                self.say(t, "warn", Text("The engine stopped while driving, at {km} km/h", km=int(km)))
            else:
                self.say(t, "info", Text("Engine stopped"))
        elif running:
            self.say(t, "info", Text("The engine is running"))
        self.running, self.running_since = running, t
        if not running and self.regen:
            self.say(t, "bad", Text("The engine stopped during the regeneration"))
            self.regen, self.regen_since = 0, None

    def _on_speed(self, v, old, t):
        self.gears.speed = (v, t)
        if self._last_speed and 0 < t - self._last_speed[1] < 3:
            dt = t - self._last_speed[1]
            self.km += (v + self._last_speed[0]) / 2 * dt / 3600
            if v > 0:
                self.moving_s += dt
        self._last_speed = (v, t)

    def _on_map(self, v, old, t):
        if self.v("baro") is not None:
            self.put("boost", (v - self.v("baro")) / 100, t)

    def _on_torque_pct(self, v, old, t):
        if self.v("torque_ref") is not None:
            self.put("torque", v * self.v("torque_ref") / 100, t)

    def _on_lambda_raw(self, v, old, t):
        self.put("lambda", v * (self.v("lambda_scale") or 2) / 65535, t)
        self._on_air(self.v("air"), None, t)

    def _on_lambda2_raw(self, v, old, t):
        self.put("lambda2", v * (self.v("lambda_scale") or 2) / 65535, t)

    def _on_air(self, v, old, t):
        ratio = self.v("lambda", 20)
        if v is None or ratio is None or ratio < 0.5:
            return
        # As on the board: air / (14.5 x lambda), 835 g per litre. Load 0 while moving = no injection.
        load = self.v("load", 20)
        cut = (self.v("speed", 5) or 0) > 0 and load is not None and load < 0.5
        rate = 0.0 if cut or not self.running else v / (14.5 * ratio) * 3600 / 835
        if self._last_rate and 0 < t - self._last_rate[1] < 20:
            self.litres += (rate + self._last_rate[0]) / 2 * (t - self._last_rate[1]) / 3600
        self._last_rate = (rate, t)
        self.put("fuel_rate", rate, t)

    def _on_regen(self, v, old, t):
        if v == self.regen:
            return
        soot = self.v("soot_m")             # the calculated one jumps by itself when a regeneration starts
        if v and not self.regen:
            self.regen_since = (t, soot)
            self.say(t, "bad", Text("REGENERATION IN PROGRESS: do not stop the engine") if soot is None else
                     Text("REGENERATION IN PROGRESS: do not stop the engine, soot {g} g", g=Number(soot, 1)))
        elif self.regen:
            t0, before = self.regen_since or (t, None)
            m, s = divmod(int(t - t0), 60)
            self.say(t, "good", Text("The regeneration ended after {m} min {s} s", m=m, s=s) if None in (before, soot) else
                     Text("The regeneration ended after {m} min {s} s, soot {before} -> {after} g", m=m, s=s,
                          before=Number(before, 1), after=Number(soot, 1)))
        self.regen = v

    def _on_regen_km(self, v, old, t):
        if old is not None and v < old - 1:
            self.say(t, "good", Text("The ECU set the distance since regeneration to zero (it was {km} km)", km=Number(old, 1)))

    def _on_soot_m(self, v, old, t):
        if v >= SOOT_NEAR:
            self.say_once("soot", t, "warn", Text("Measured soot {g} g: the regeneration is near", g=Number(v, 1)))

    def _on_ash(self, v, old, t):
        if v > ASH_YELLOW:
            self.say_once("ash", t, "warn", Text("Ash {g} g: over {limit} g", g=Number(v, 1),
                                                 limit=ASH_RED if v > ASH_RED else ASH_YELLOW))

    def _on_coolant(self, v, old, t):
        if old is not None and old < COOLANT_WARM <= v:
            self.say_once("warm", t, "good", Text("The coolant reached {c} C", c=COOLANT_WARM))
        if v >= COOLANT_HOT:
            self.say_once("hot", t, "bad", Text("Coolant at {c} C", c=v))

    def _on_volts(self, v, old, t):
        if self.running and t - self.running_since > 10 and not VOLTS_LOW <= v <= VOLTS_HIGH:
            self.say_once("volts", t, "warn", Text("Voltage {v} V with the engine running", v=Number(v, 1)))

    def _on_codes(self, v, old, t):
        if v != old and (v or old):
            self.say(t, "warn" if v else "good", Text("Stored fault codes: {n}", n=v))

    def _check_silence(self, t):
        silent = self.last_answer is not None and t - self.last_answer > SILENCE_S
        if silent and "silent" not in self._said:
            self._said.add("silent")
            self.say(t, "warn", Text("The ECU no longer answers (ignition off?)"))
            self.gears.forget()
            self.running = self._last_speed = self._last_rate = None
            if self.regen:
                self.regen, self.regen_since = None, None
        elif not silent and "silent" in self._said:
            self._said.discard("silent")
            self.say(t, "info", Text("The ECU answers again"))

    # ------------------------------------- the comparison with the car's display

    def note(self, t, text):
        """Any note is an event. "bord zero" = the car's computer was reset now; "bord mediu 5,8",
        "bord instant 7", "bord km 12,3", "bord ulei 90" are compared with ours.
        In English: "dash zero", "dash average 5.8", "dash instant 7", "dash km 12.3", "dash oil 90"."""
        self.say(t, "info", Text("Note: {text}", text=text))
        words = text.lower().replace(",", ".").split()
        if len(words) < 2 or words[0] not in DASH:
            return
        what = DASH_WORDS.get(words[1], words[1])
        if what == "zero":
            self._dash_zero = (self.km, self.litres)
            return
        try:
            car = float(words[2])
        except (IndexError, ValueError):
            return
        if not car > 0:
            return
        name, ours = self._ours(what, t)
        if ours:
            self.comparisons.append((t, name, car, ours, (ours / car - 1) * 100))

    def _ours(self, what, t):
        """(name, our value or None) for what was read on the car's display."""
        km, litres = self.km - self._dash_zero[0], self.litres - self._dash_zero[1]
        if what == "average":
            return "average, l/100 km", litres / km * 100 if km >= 1 and litres > 0 else None
        if what == "instant":
            # The average of the last 10 s: the figure on the display is smoothed too.
            v, rate = self._mean("speed", t), self._mean("fuel_rate", t)
            return "instant, l/100 km", rate / v * 100 if v and rate and v > 20 else None
        if what == "km":
            return "distance, km", km if km >= 1 else None
        if what == "oil":
            return "oil, C", self.v("oil", 60)
        return "", None

    def _mean(self, key, t):
        x = [v for s, v in list(self.history.get(key, ()))[-20:] if t - 10 <= s <= t + 1]
        return sum(x) / len(x) if x else None

    # --------------------------------------------------------------- events

    def say(self, t, kind, text):
        self.events.append((t, kind, text))

    def say_once(self, key, t, kind, text):
        if key not in self._said:
            self._said.add(key)
            self.say(t, kind, text)


def read_whole(capture):
    """The model after the whole file, with the notes written in the page."""
    m = Model(read_notes(capture))
    with open(capture, "rb") as f:
        for raw in f:
            m.line(raw.rstrip(b"\r\n"))
    return m
