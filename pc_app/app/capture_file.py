"""Reads a whole capture (from the PC or from the SD card) once, line by line."""
from collections import Counter, defaultdict

import can_format as cf
from i18n import tr
from isotp import IsoTp, Tp20, id_text
from uds import Uds, is_diagnostic


class Segment:
    """From one start of the board to the next."""

    def __init__(self, t):
        self.t0 = self.t1 = t
        self.seq = None
        self.info, self.stat = {}, {}         # what the board says about itself; the last STAT
        self.lost = self.gaps = 0
        self.sync, self.rtc = None, []
        self.offset, self.clock = None, ""    # real time minus the board's clock; after which clock


class IdStat:
    def __init__(self):
        self.n = 0
        self.last = None
        self.intervals = Counter()            # ms between frames
        self.dlc = Counter()
        self.data = None


class Capture:
    def __init__(self, path):
        self.path = path
        self.segments = []
        self.kinds = Counter()                # kind of line -> how many
        self.ids = defaultdict(IdStat)
        self.notes = []                       # (PC time or None, text, seg, t)
        self.pc = []
        self.duplicates = self.messages = 0
        self.iso, self.uds = IsoTp(), Uds()
        self.tp = Tp20(self.uds.event)
        self.absolute, self._base = False, []
        self._last_id, self._last_dlc = None, 0

    @property
    def lost(self):
        return sum(s.lost for s in self.segments)

    def place_in_time(self):
        for s in self.segments:
            if s.sync is not None:
                s.offset, s.clock = s.sync, tr("the PC's clock")
            elif s.rtc:
                s.offset, s.clock = sorted(s.rtc)[len(s.rtc) // 2], tr("the board's clock (1 s accuracy)")
        self.absolute = bool(self.segments) and all(s.offset is not None for s in self.segments)
        start, self._base = 0.0, []
        for s in self.segments:
            if self.absolute:
                self._base.append(s.offset)
            else:
                self._base.append(start - s.t0 / 1e6)
                start += (s.t1 - s.t0) / 1e6 + 1

    def common(self, seg, t):
        """Common time, in seconds, over all the starts of the board."""
        return self._base[seg] + t / 1e6

    def clock(self, common, date=False):
        if self.absolute:
            s = cf.to_time(common)
            return s if date else s[11:]
        return "+%.3f s" % common

    def timed_notes(self):
        """[(common time, text)]"""
        r = []
        for time, text, seg, t in self.notes:
            if self.absolute and time is not None:
                r.append((time, text))
            elif seg is not None:
                offset = self.segments[seg].offset
                # The time is that of the key press; the line comes later in the file.
                r.append((self.common(seg, (time - offset) * 1e6 if None not in (time, offset) else t), text))
        return sorted(r)

    # -------------------------------------------------------------- reading

    def _pc_line(self, line):
        s = self.segments[-1] if self.segments else None
        if line.kind == "NOTE":
            self.notes.append((line.time, line.text, len(self.segments) - 1 if s else None, s.t1 if s else None))
        elif line.kind == "SYNC":
            try:
                offset = line.time - int(line.text.partition("t=")[2], 16) / 1e6
            except (ValueError, OverflowError):
                return
            if s is not None:
                s.sync = offset if s.sync is None else min(s.sync, offset)
        else:
            self.pc.append((line.time, line.kind, line.text))

    def _enter(self, kind, x):
        """Puts a record in its segment; False when it was already seen."""
        s = self.segments[-1] if self.segments else None
        boot = x.fields.get("boot") if kind == "M" else None
        if s is None or x.t + 1000000 < s.t1 or (boot and s.info.get("boot", boot) != boot):
            s = Segment(x.t)
            self.segments.append(s)
            self.iso.abandon(tr("the board restarted"))
            self.uds.new_segment()
            self.tp.reset()
        elif x.seq <= s.seq:
            self.duplicates += 1
            return False
        elif cf.first_seq(x) > s.seq + 1:
            n = cf.first_seq(x) - s.seq - 1
            s.lost += n
            s.gaps += 1
            self.iso.gap(n)
            self.uds.gap()
        s.seq, s.t1 = x.seq, max(s.t1, x.t)
        return True

    def _marker(self, x):
        s = self.segments[-1]
        if x.name == "STAT":
            s.stat = x.fields
            return
        if x.name == "REPEAT":
            self._repeat(x)
            return
        if x.name in ("START", "INFO", "MODE", "RTC"):
            old_mode = s.info.get("mode")
            s.info.update(x.fields)
            if x.fields.get("rtc_ok") == "1":
                time = cf.to_seconds(x.fields.get("rtc", ""))
                if time is not None:
                    s.rtc.append(time - x.t / 1e6)
            if x.name == "INFO" and old_mode == s.info.get("mode"):
                return
        if x.name == "CAR":                 # said again at the start of every file: shown when it changes, without the VIN
            car = cf.car_text(x.fields)
            if not car or car == s.info.get("car"):
                return
            s.info["car"] = car
            self.uds.event(len(self.segments) - 1, x.t, "", "", "BOARD", "CAR " + car)
            return
        text = "%s %s" % (x.name, " ".join("%s=%s" % p for p in x.fields.items()))
        self.uds.event(len(self.segments) - 1, x.t, "", "", "BOARD", text)

    def _repeat(self, x):
        """The frames the board grouped, because the way to the card or to the PC was too slow."""
        n, seg = cf.repeated(x), len(self.segments) - 1
        self.kinds["F"] += n
        i = self._last_id
        if i is not None and n:
            i.n += n
            i.dlc[self._last_dlc] += n
            i.intervals[round((x.t - i.last[1]) / 1000 / n)] += n
            i.last = (seg, x.t)

    def _frame(self, x):
        """-> a whole diagnostic message or None."""
        seg = len(self.segments) - 1
        i = self.ids[(id_text(x.id, x.ext), x.dir)]
        i.n += 1
        if i.last is not None and i.last[0] == seg:
            i.intervals[round((x.t - i.last[1]) / 1000)] += 1
        i.last = (seg, x.t)
        i.dlc[x.dlc] += 1
        self._last_id, self._last_dlc = i, x.dlc
        # Bytes are shown only for the IDs that surely carry no diagnostics (seed, key).
        if (x.ext and x.id >> 16 == 0x17F0) or (not x.ext and x.id < 0x200):
            i.data = x.data
        if x.rtr or self.tp.frame(seg, x) or not is_diagnostic(x.id, x.ext):
            return None
        return self.iso.frame(seg, x)


def read_capture(path, on_message=None):
    """-> Capture. on_message is called with every diagnostic message, in order."""
    r = Capture(path)
    with open(path, "rb") as f:
        for raw in cf.read_lines(f):
            kind, x = cf.parse_line(raw)
            r.kinds[kind] += 1
            if kind == "PC":
                r._pc_line(x)
            elif kind in ("F", "M") and r._enter(kind, x):
                if kind == "M":
                    r._marker(x)
                    continue
                m = r._frame(x)
                if m is not None:
                    r.messages += 1
                    r.uds.message(m)
                    if on_message:
                        on_message(m)
    r.uds.finish()
    r.place_in_time()
    return r
