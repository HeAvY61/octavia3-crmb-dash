"""The logs of the card over the USB cable, from V13.7 on: docs/FORMAT_EN.md, "The files of the card".

The thread that records (recorder.py) keeps the port. It gives every $L line to Cable and writes the
few commands of Cable to the board; nothing of this reaches the car or the file of the capture.
"""
import base64
import binascii
import json
import queue
import threading

import board_find
import board_logs
import can_format as cf
from app_info import LOGS_DIR
from board_api import JSON_MAX, BoardError
from board_update import newer

WITHOUT = "V13.6"           # the last version without this
PREFIX = b"$L,"
ANSWER_S, TRIES, LOOK_S = 10, 5, 10


class Lost(Exception):
    """A line did not arrive whole."""


class Cable:
    """The same calls as board_api.Board, for board_logs.py. One request at a time."""

    def __init__(self):
        self.commands = queue.Queue()       # for the thread with the port
        self.open = False                   # the port is open and can be written to
        self._number, self._waiting = 0, (b"", queue.Queue())

    # ------------------------------------------- from the thread with the port

    def take(self, line):
        """A line with a wrong checksum is skipped: the next one shows that it is missing."""
        body, _, crc = line.strip()[1:].rpartition(b"*")
        parts = body.split(b",", 3)
        tag, lines = self._waiting
        if len(parts) == 4 and parts[1] == tag and crc == b"%04X" % cf.crc16(body):
            lines.put(parts[2:])

    def opened(self, can_write):
        self.open = can_write

    def lost(self):
        self.open = False
        while not self.commands.empty():
            self.commands.get_nowait()
        self._waiting[1].put(None)

    # ---------------------------------------------------- from the one who asks

    def _once(self, command, at=0):
        """The pieces of one answer, starting with the byte at."""
        if not self.open:
            raise BoardError("cable")
        self._number = self._number % 255 + 1
        tag, lines = b"%02X" % self._number, queue.Queue()
        self._waiting = tag, lines
        self.commands.put(command.replace("#", tag.decode()).encode() + b"\n")
        ended = False
        try:
            while True:
                try:
                    what, rest = lines.get(timeout=ANSWER_S)
                except (queue.Empty, TypeError):            # None: the cable was pulled out
                    raise BoardError("cable") from None
                ended = what in (b"END", b"NO")
                if what == b"NO":
                    raise BoardError(rest.decode("ascii", "replace"))
                if what == b"END":
                    if int(rest) != at:
                        raise Lost
                    return
                if int(what, 16) != at:
                    raise Lost
                data = base64.b64decode(rest)
                at += len(data)
                yield data
        except (ValueError, binascii.Error):
            raise Lost from None
        finally:
            self._waiting = b"", queue.Queue()
            if not ended:
                self.commands.put(b"STOP\n")

    def files(self):
        for _ in range(TRIES):
            text = b""
            try:
                for piece in self._once("LIST #"):
                    text += piece
                    if len(text) > JSON_MAX:
                        raise BoardError("cable")
                return json.loads(text)["files"]
            except (Lost, ValueError, KeyError):
                continue
        raise BoardError("cable")

    def file(self, name, start=0):
        """After a lost line it goes on from there; it gives up after TRIES without a new byte."""
        tries = 0
        while True:
            try:
                for piece in self._once("READ # %s %d" % (name, start), start):
                    start, tries = start + len(piece), 0
                    yield piece
                return
            except Lost:
                tries += 1
                if tries == TRIES:
                    raise BoardError("cable") from None

    def copied(self, name, size):
        for _ in range(TRIES):
            try:
                for _ in self._once("DONE # %s %d" % (name, size)):
                    pass
                return
            except Lost:
                continue
        raise BoardError("cable")


class CableLogs(threading.Thread):
    """Copies the new logs while the capture runs over the cable, with the same choice as over Wi-Fi."""

    def __init__(self, recorder, folder=LOGS_DIR):
        super().__init__(daemon=True)
        self.recorder, self.copier = recorder, board_logs.Copier(folder)
        self._asked = threading.Event()

    def copy_now(self):
        self._asked.set()

    def _version(self):
        return self.recorder.c.info.get("fw", "") if self.recorder.cable.open else ""

    def state(self):
        """For the page: nothing without the cable; old: this board does not have the logs over it."""
        version = self._version()
        if not version.startswith("V"):
            return {}
        return {**self.copier.state(), "by": "cable"} if newer(version, WITHOUT) else {"old": version}

    def run(self):
        while True:
            self.step()
            self._asked.wait(LOOK_S)

    def step(self):
        asked = self._asked.is_set()
        self._asked.clear()
        if "by" not in self.state():
            self.copier.files = []
            return
        try:
            self.copier.files = self.recorder.cable.files()
            self.copier.look_error = ""
            if asked or board_find.load()["copy"] and self.copier.may_try():
                self.copier.copy(self.recorder.cable)
        except (BoardError, OSError) as e:
            self.copier.look_error = e
