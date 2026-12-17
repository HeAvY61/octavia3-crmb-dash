"""Plays an old capture again, as if the drive were happening now.

It only reads the file, through the same calculations as the live page, so the values, the charts
and the events come at the moments they came then. A capture being written meanwhile is not touched.
"""
import math
import os
import re
import threading
import time

from follower import Follower
from live import Model, read_notes
from page_state import page_state

SPEEDS = (1, 2, 5, 10, 30)
CAPTURES_MAX = 200          # how many are offered in the page
STALE_S = 5                 # without new data for this long, the live capture is not running, or a value is too old
POINTS = 600                # how many speeds are kept along the bar
RECEIVED = re.compile(rb"\$F,[0-9A-F]+,[0-9A-F]+,R")     # a frame from the car; "T" is only what the board asked


def has_car(path):
    """False when nothing came from the car: the board was on the desk, or the ignition was off."""
    with open(path, "rb") as f:
        return any(RECEIVED.match(line) for line in f)


class Playback:
    """One capture, at one moment of it."""

    def __init__(self, path):
        self.path, self.speed, self.playing, self.at = path, 1, True, 0.0
        self.notes = read_notes(path)
        self.lock = threading.Lock()
        self._measure()
        self.car = has_car(path)
        self._file = open(path, "rb")
        self._rewind()
        self._read_up_to(0.0)

    def _measure(self):
        """Reads the whole file once, for its length and the speed along it. A file from the card has the board's clock, or only seconds."""
        for self.clock in ("PC", "board", "counter"):
            m, self.start, speeds = Model(clock=self.clock), None, {}
            with open(self.path, "rb") as f:
                for line in f:
                    m.line(line.rstrip(b"\r\n"))
                    if self.start is None:
                        self.start = m.now
                    elif "speed" in m.values:
                        v, t = m.values["speed"]
                        speeds[int(t - self.start)] = round(v)
            if self.start is not None:
                self.length = m.now - self.start
                self._keep_speeds(speeds)
                return
        raise ValueError("nothing to play")

    def _keep_speeds(self, speeds):
        """speeds: second -> km/h. Kept: one every self.step seconds, None where the car said nothing."""
        self.step = max(1, math.ceil(self.length / POINTS))
        self.speeds = [next((speeds[s] for s in range(at, at - STALE_S, -1) if s in speeds), None)
                       for at in range(0, int(self.length) + 1, self.step)]

    def _rewind(self):
        self.model, self.ended = Model(self.notes, self.clock), False
        self._file.seek(0)

    def _read_up_to(self, at):
        """Forward: reads on. Backward: from the beginning of the file again."""
        if at < self.at:
            self._rewind()
        self.at = at
        while not self.ended and (self.model.now is None or self.model.now < self.start + at or at >= self.length):
            line = self._file.readline()
            self.ended = not line
            self.model.line(line.rstrip(b"\r\n"))
        self._moved = time.monotonic()

    def _advance(self):
        """The time that passed since the last request. With the page closed for a while, it waits."""
        now = time.monotonic()
        if self.playing:
            self._read_up_to(min(self.length, self.at + min(2, now - self._moved) * self.speed))
            self.playing = self.at < self.length
        self._moved = now

    def state(self, minutes):
        with self.lock:
            self._advance()
            s = page_state(self.model, os.path.basename(self.path), 0, minutes)
            s["playback"] = {"at": round(self.at, 1), "length": round(self.length, 1), "playing": self.playing, "speed": self.speed, "car": self.car,
                             # Without the clock of the PC or of the board only the seconds are known.
                             "start": None if self.clock == "counter" else self.start, "step": self.step, "speeds": self.speeds}
            return s

    def play(self, on):
        with self.lock:
            self._advance()
            if on and self.at >= self.length:
                self._read_up_to(0.0)
            self.playing = on

    def set_speed(self, speed):
        with self.lock:
            self._advance()
            self.speed = speed

    def move_to(self, at):
        with self.lock:
            self._read_up_to(min(self.length, max(0.0, at)))

    def close(self):
        with self.lock:
            self._file.close()


class Player:
    """What the page shows: the live capture, or an old one chosen by the user."""

    def __init__(self, follower: Follower):
        self.live, self.playback = follower, None
        self.folder = os.path.dirname(os.path.abspath(follower.fixed)) if follower.fixed else follower.folder
        self._car = {}              # name -> (bytes, has_car): a file is read again only if it grew without the car

    def _has_car(self, name, size):
        known = self._car.get(name)
        if not known or not known[1] and known[0] != size:
            known = self._car[name] = size, has_car(os.path.join(self.folder, name))
        return known[1]

    def captures(self):
        """[(name, bytes, has_car)], newest first."""
        try:
            files = [x for x in os.scandir(self.folder) if x.name.lower().endswith(".log") and x.is_file()]
            files.sort(key=lambda x: x.stat().st_mtime, reverse=True)
            return [(x.name, x.stat().st_size, self._has_car(x.name, x.stat().st_size)) for x in files[:CAPTURES_MAX]]
        except OSError:
            return []

    def newest_with_car(self):
        """The path of the newest capture with something to see, or None."""
        return next((os.path.join(self.folder, name) for name, _, car in self.captures() if car), None)

    def open(self, path):
        """Returns False when the file has nothing to play."""
        try:
            new = Playback(path)
        except (OSError, ValueError):
            return False
        old, self.playback = self.playback, new
        if old:
            old.close()
        return True

    def close(self):
        old, self.playback = self.playback, None
        if old:
            old.close()

    def command(self, x):
        """One wish of the page: {"open": name}, {"close": true}, {"playing": bool}, {"speed": n} or {"at": seconds}."""
        if not isinstance(x, dict) or len(x) != 1:
            return False
        (what, value), = x.items()
        if what == "open":
            # Only a name offered by captures(): the page cannot ask for another file.
            return value in [name for name, *_ in self.captures()] and self.open(os.path.join(self.folder, value))
        if what == "close":
            self.close()
            return True
        p, is_number = self.playback, isinstance(value, (int, float)) and not isinstance(value, bool)
        if p is None:
            return False
        if what == "playing" and isinstance(value, bool):
            p.play(value)
        elif what == "speed" and is_number and value in SPEEDS:
            p.set_speed(value)
        elif what == "at" and is_number and 0 <= value < 1e9:
            p.move_to(float(value))
        else:
            return False
        return True

    def state(self, minutes=10):
        p = self.playback
        try:
            s = p and p.state(minutes)
        except ValueError:          # closed between the two lines
            s = None
        if not s:
            return self.live.state(minutes)
        m = self.live.model
        # A regeneration happening now is said even while an old drive is on the screen.
        s["playback"]["live_regen"] = bool(m.regen and m.running and self.live.age() < STALE_S)
        return s

    def write_note(self, text):
        """Notes belong to the capture being written, not to an old one."""
        return not self.playback and self.live.write_note(text)
