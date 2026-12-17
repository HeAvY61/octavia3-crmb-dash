"""Invented captures for the tests. No serial port is opened."""
import os
import shutil
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
APP = os.path.join(ROOT, "app")
sys.path[:0] = [HERE, APP]

import can_format as cf     # noqa: E402
import i18n                 # noqa: E402
import live                 # noqa: E402

i18n.SETTINGS = os.path.join(tempfile.gettempdir(), "octavia3_pc_no_such_settings.json")       # never the user's choice
T0 = cf.to_seconds("2026-12-15T10:00:00")


def in_both_languages(test):
    """Runs a test once in each language, then goes back to English."""
    def run(self):
        for language in i18n.LANGUAGES:
            with self.subTest(language=language):
                i18n.set_language(language)
                try:
                    test(self)
                finally:
                    i18n.set_language("en")
    run.__name__, run.__doc__ = test.__name__, test.__doc__
    return run


class Board:
    """Writes a capture as the board does: frames, ISO-TP, markers. Time is in seconds."""

    def __init__(self, t=1.0, boot="00C0FFEE", start=True):
        self.t, self.seq, self.b, self.boot = t, 0, [], boot
        if start:
            self.marker("START", fmt=1, fw="V12.4", boot=boot, reset="POWERON")
            self.marker("MODE", mode="NORMAL", bitrate=500000)

    def _put(self, line):
        self.b.append(line)
        self.seq += 1

    def marker(self, name, **fields):
        self._put(cf.marker_line(self.seq, int(self.t * 1e6), name, **fields))

    def frame(self, direction, can_id, data, ext=False, dt=0.001):
        self.t += dt
        self._put(cf.frame_line(self.seq, int(self.t * 1e6), direction, can_id, bytes(data), ext))

    @staticmethod
    def frames(data, padding=0x55):
        """The ISO-TP frames of a message."""
        data = bytes(data)
        if len(data) <= 7:
            return [bytes([len(data)]) + data + bytes([padding]) * (7 - len(data))]
        r = [bytes([0x10 | len(data) >> 8, len(data) & 255]) + data[:6]]
        for n, i in enumerate(range(6, len(data), 7), 1):
            r.append((bytes([0x20 | n & 15]) + data[i:i + 7]).ljust(8, bytes([padding])))
        return r

    def ask(self, digits, can_id=0x7E0, d="R", dt=0.05):
        for i, c in enumerate(self.frames(bytes.fromhex(digits))):
            self.frame(d, can_id, c, dt=dt if i == 0 else 0.001)

    def answer(self, digits, can_id=0x7E8, dt=0.010, flow_control=None):
        for i, c in enumerate(self.frames(bytes.fromhex(digits), 0xAA)):
            self.frame("R", can_id, c, dt=dt if i == 0 else 0.001)
            if i == 0 and c[0] >> 4 == 1 and flow_control:
                self.frame(flow_control, can_id - 8, bytes.fromhex("3000010000000000"))

    def text(self, b):
        self.b.append(b)

    def pc(self, kind, text="", dt=0.0):
        self.b.append(cf.pc_line(T0 + self.t + dt, kind, text))

    def sync(self):
        self.pc("SYNC", "t=%X" % int(self.t * 1e6), dt=0.002)


class Car(Board):
    """The board, plus the answers of the engine."""

    def __init__(self, **k):
        super().__init__(**k)
        self.exact_sync()

    def exact_sync(self):
        self.pc("SYNC", "t=%X" % int(self.t * 1e6))

    def say(self, *data, dt=0.05):
        for i, c in enumerate(self.frames(data)):
            self.frame("R", 0x7E8, c, dt=dt if i == 0 else 0.001)

    def drive(self, rpm, km, seconds):
        for _ in range(int(seconds / 0.2)):
            r = int(rpm * 4)
            self.say(0x41, 0x0C, r >> 8, r & 255, dt=0.1)
            self.say(0x41, 0x0D, km, dt=0.1)

    def model(self):
        m = live.Model()
        for line in self.b:
            m.line(line.rstrip(b"\n"))
        return m


class Base(unittest.TestCase):
    def setUp(self):
        i18n.set_language("en")
        self.d = tempfile.mkdtemp(prefix="can_")
        self.addCleanup(shutil.rmtree, self.d, True)

    def write(self, content, name="c.log", mode="wb"):
        path = os.path.join(self.d, name)
        with open(path, mode) as f:
            f.write(b"".join(content) if isinstance(content, list) else content)
        return path

    def read(self, *names):
        with open(os.path.join(self.d, *names), encoding="utf-8-sig") as f:
            return f.read()

    def outputs(self, folder):
        return {name: self.read(folder, name) for name in os.listdir(os.path.join(self.d, folder))}
