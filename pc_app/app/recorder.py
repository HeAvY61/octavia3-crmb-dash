"""Writes everything the board sends into the capture file, without the files of its card ($L, cable.py).

The reading thread writes straight to the file; the screen is another thread. When the window is
blocked (for example by text selected with the mouse), the capture goes on.

The words written in the file (CAPTURE, PORT open, NOTE...) are part of its format and are
the same in every language: see docs/FORMAT_EN.md.
"""
import os
import queue
import threading
import time
from datetime import datetime, timezone

import can_format as cf
from app_info import VERSION
from cable import PREFIX, Cable
from i18n import tr
from serial_port import PortBusy, PortLost


class Counters:
    def __init__(self):
        self.bytes = self.frames = self.sent = self.bad = 0
        self.lost = self.restarts = self.disconnections = 0
        self.board = {}             # the last STAT
        self.info = {}              # START / INFO / MODE
        self.connected = False
        self.status = tr("starting")


class Recorder(threading.Thread):
    """open_port: a function without arguments -> an object with read() / close() and, on the cable, write()."""

    def __init__(self, open_port, path, port_name="", retry_s=0.5):
        super().__init__(daemon=True)
        self.open_port, self.path, self.retry_s = open_port, path, retry_s
        self.f = open(path, "xb", buffering=0)      # never overwrites
        self.c = Counters()
        self.notes = queue.Queue()
        self.stop = threading.Event()
        self.error = None
        self.cable = Cable()
        self._rest = b""                # unfinished line, only for the counters
        self._held, self._middle = b"", False   # a line that may be one of the cable; the last byte was not \n
        self._at_start = True           # the last byte in the file is \n
        self._note_waits_since = None
        self._seq = self._t = self._boot = None
        self._sync_at = 0.0
        # A clock that does not jump if Windows corrects its time during the capture.
        now = datetime.now().replace(tzinfo=timezone.utc).timestamp()
        self._base = now - time.perf_counter()
        self._pc("CAPTURE", "version=%s;port=%s" % (VERSION, port_name))

    def time(self):
        return self._base + time.perf_counter()

    def note(self, text, at=None):
        self.notes.put((self.time() if at is None else at, text))

    # -------------------------------------------------------------- writing

    def _write(self, b):
        view = memoryview(b)
        while view:
            n = self.f.write(view)
            if not n:
                raise OSError("incomplete write")
            view = view[n:]
        self._at_start = b.endswith(b"\n")

    def _pc(self, kind, text="", at=None):
        self._write((b"" if self._at_start else b"\n") + cf.pc_line(self.time() if at is None else at, kind, text))

    def _write_notes(self, now=False):
        if self.notes.empty():
            self._note_waits_since = None
            return
        if not self._at_start and not now:
            # Waits for the end of the line, so that the note does not break a frame.
            self._note_waits_since = self._note_waits_since or time.monotonic()
            if time.monotonic() - self._note_waits_since < 0.5:
                return
        while True:
            try:
                at, text = self.notes.get_nowait()
            except queue.Empty:
                break
            self._pc("NOTE", text, at)
        self._note_waits_since = None

    # ------------------------------------------------- the files of the card

    def _without_files(self, b):
        b, self._held = self._held + b, b""
        if PREFIX not in b and b[-1:] != b"$" and b[-2:] != b"$L":
            self._middle = b[-1:] != b"\n"
            return b
        lines = b.split(b"\n")
        last, kept, starts = lines.pop(), [], not self._middle
        for line in lines:
            if starts and line.startswith(PREFIX):
                self.cable.take(line)
            else:
                kept.append(line + b"\n")
            starts = True
        if last and starts and PREFIX.startswith(last[:3]) and len(last) < cf.LINE_MAX:
            self._held, last = last, b""
        self._middle = bool(last) or not starts
        return b"".join(kept) + last

    # ------------------------------------------------------------- counting

    def _count(self, b):
        parts = (self._rest + b).split(b"\n")
        self._rest = parts.pop()[-cf.LINE_MAX:]
        for line in parts:
            kind, x = cf.parse_line(line)
            if kind == "BAD":
                self.c.bad += 1
            elif kind in ("F", "M"):
                self._count_record(kind, x)

    def _count_record(self, kind, x):
        c = self.c
        boot = x.fields.get("boot") if kind == "M" else None
        if self._seq is not None:
            # The restart first: the new numbering is not compared with the old one.
            if x.t + 1000000 < self._t or (boot and self._boot and boot != self._boot):
                c.restarts += 1
                self._boot = None
            else:
                c.lost += max(0, cf.first_seq(x) - self._seq - 1)
        self._boot = boot or self._boot
        self._seq, self._t = x.seq, x.t
        if kind == "F":
            c.frames += 1
            c.sent += x.dir == "T"
        elif x.name == "REPEAT":
            c.frames += cf.repeated(x)
        elif x.name == "STAT":
            c.board = x.fields
        elif x.name in ("START", "INFO", "MODE"):
            c.info = {**c.info, **x.fields}
        elif x.name == "CAR":
            c.info = {**c.info, "car": cf.car_text(x.fields)}

    def _receive(self, b):
        # A USB packet often ends in the middle of a line. The PC's lines are put after
        # the last whole line, before the unfinished piece.
        b = self._without_files(b)
        if not b:
            return
        at, before = self.time(), self._t
        self.c.bytes += len(b)
        self._count(b)
        i = b.rfind(b"\n") + 1
        if i:
            self._write(b[:i])
            self._write_notes()
            now = time.monotonic()
            if self._t is not None and self._t != before and now - self._sync_at >= 2:
                self._sync_at = now
                self._pc("SYNC", "t=%X" % self._t, at)
        if i < len(b):
            self._write(b[i:])

    # ----------------------------------------------------------- the thread

    def _connect(self):
        """The open port, or None after a short wait."""
        try:
            port = self.open_port()
            self.c.connected, self.c.status = True, tr("connected")
            self._sync_at = 0.0
            self._pc("PORT", "open")
            self.cable.opened(hasattr(port, "write"))
            return port
        except PortBusy:
            self.c.status = tr("PORT IN USE by another program (close the Serial Monitor / Arduino)")
        except (PortLost, OSError) as e:
            self.c.status = tr("waiting for the board ({why})", why=e)
        self._write_notes(True)
        self.stop.wait(self.retry_s)
        return None

    def _disconnected(self, why):
        self.c.connected = False
        self.cable.lost()
        self._rest = self._held = b""
        self._middle = False
        self.c.disconnections += 1
        self._pc("PORT", "lost: %s" % why)

    def run(self):
        port = None
        try:
            while not self.stop.is_set():
                if port is None:
                    port = self._connect()
                    continue
                try:
                    while not self.cable.commands.empty():
                        port.write(self.cable.commands.get_nowait())
                    b = port.read()
                except PortLost as e:
                    port.close()
                    port = None
                    self._disconnected(e)
                    continue
                if b:
                    self._receive(b)
                self._write_notes()
            self._write_notes(True)
            self._pc("STOP", "bytes=%d;frames=%d" % (self.c.bytes, self.c.frames))
        except Exception as e:          # first of all a full disk
            self.error = "%s: %s" % (type(e).__name__, e)
            self.c.connected, self.c.status = False, tr("STOPPED: ") + self.error
        finally:
            self.cable.lost()
            if port is not None:
                port.close()

    def flush_to_disk(self):
        """Every 2 seconds, on another thread: the data reaches the disk even if the power goes."""
        while not self.stop.wait(2):
            try:
                os.fsync(self.f.fileno())
            except (OSError, ValueError):
                pass
