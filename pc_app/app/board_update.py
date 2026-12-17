"""A new version of the board's program: is the file good, send it, see that it works.

The board installs nothing by itself: after the announcement it waits until the user presses
"Install" on its screen. docs/NETWORK_EN.md, the part about updates.
"""
import glob
import hashlib
import os
import re
import struct
import time

from app_info import FIRMWARE_DIR
from board_api import BoardError, BoardGone, fields
from i18n import Text

IDENTITY = re.compile(rb"OCTAVIA3-DASH;board=([a-z0-9-]{1,31});version=(V[0-9][A-Za-z0-9._-]{0,14});")
CHIP_ESP32S3 = 9
SIZE_MAX = 0x300000                     # one of the two places for the program
PIECE = 4096
ASK_S, USER_S, RESTART_S = 1.0, 300, 150


BAD = {"not a program of this board": Text("not a program of this board"), "too large": Text("too large"), "not a program": Text("not a program"),
       "for another chip": Text("for another chip"), "cut": Text("cut"), "damaged": Text("damaged")}


class BadImage(Exception):
    """The file must not be sent."""

    def __str__(self):
        return str(BAD[self.args[0]])


class Image:
    """A .bin file, checked whole. Raises BadImage."""

    def __init__(self, path):
        self.path = path
        with open(path, "rb") as f:
            self.data = f.read(SIZE_MAX + 1)
        self._check()
        found = set(IDENTITY.findall(self.data))
        if len(found) != 1:
            raise BadImage("not a program of this board")
        board, version = found.pop()
        self.board, self.version, self.size = board.decode(), version.decode(), len(self.data)
        self.sha256 = hashlib.sha256(self.data).hexdigest()

    def _check(self):
        """The format of Espressif: header, segments, a checksum byte, SHA-256."""
        b = self.data
        if len(b) > SIZE_MAX:
            raise BadImage("too large")
        if len(b) < 100 or b[0] != 0xE9:
            raise BadImage("not a program")
        if struct.unpack_from("<H", b, 12)[0] != CHIP_ESP32S3:
            raise BadImage("for another chip")
        at, check = 24, 0xEF
        for _ in range(b[1]):
            if at + 8 > len(b):
                raise BadImage("cut")
            size, = struct.unpack_from("<I", b, at + 4)
            part = b[at + 8:at + 8 + size]
            if len(part) != size:
                raise BadImage("cut")
            for x in part:
                check ^= x
            at += 8 + size
        at = (at // 16 + 1) * 16        # the checksum is the last byte of a group of 16
        if at > len(b):
            raise BadImage("cut")
        if b[at - 1] != check or b[23] != 1 or b[at:] != hashlib.sha256(b[:at]).digest():
            raise BadImage("damaged")

    def pieces(self):
        return (self.data[i:i + PIECE] for i in range(0, self.size, PIECE))


def _order(version):
    """V13.6-t2 < V13.6 < V13.10"""
    main, _, trial = version[1:].partition("-")
    return [int(x) for x in re.findall(r"\d+", main)], not trial, [int(x) for x in re.findall(r"\d+", trial)]


def newer(a, b):
    return _order(a) > _order(b)


def files(folder=FIRMWARE_DIR):
    return sorted(glob.glob(os.path.join(folder, "*.bin")))


def newest_first(images):
    return sorted(images, key=lambda x: _order(x.version), reverse=True)


def versions(folder=FIRMWARE_DIR):
    """The good files, the newest version first, and the bad ones with the reason."""
    good, bad = [], []
    for path in files(folder):
        try:
            good.append(Image(path))
        except (BadImage, OSError) as e:
            bad.append((os.path.basename(path), str(e)))
    return newest_first(good), bad


class Update:
    """One sending. step: what happens now, for the page and for the command line."""
    STEPS = ("announce", "confirm", "send", "write", "restart", "trial", "done")

    def __init__(self, board, image, changed=lambda update: None, sleep=time.sleep):
        self.board, self.image, self.changed, self.sleep = board, image, changed, sleep
        self.step, self.sent, self.cancelled = "announce", 0, False

    def _go(self, step):
        self.step = step
        self.changed(self)

    def offer(self):
        return fields(version=self.image.version, board=self.image.board, bytes=self.image.size, sha256=self.image.sha256)

    def _pieces(self):
        self.sent = 0
        if self.step != "send":
            self._go("send")            # once more, signed with a new number
        for piece in self.image.pieces():
            yield piece
            self.sent += len(piece)
            self.changed(self)
        self._go("write")               # it has everything; it answers after it has written the flash

    def run(self):
        """Returns when the new version works. BoardError.word says why not."""
        before = self.board.hello()["boot"]
        self.board.ask("POST", "/v1/update", self.offer())
        self._go("confirm")
        self._wait_for_the_user()
        self._go("send")
        try:
            self.board.send("/v1/update", self._pieces, self.image.size, self.image.sha256)
        except BoardGone:
            if self.sent < self.image.size:
                raise
            # It has everything and writes it; only the answer was lost. What it does next says the rest.
        self._go("restart")
        self._wait_for_the_new(before)
        self._go("done")

    def cancel(self):
        """Before the sending starts, the question disappears from the board too."""
        self.cancelled = True
        if self.step == "confirm":
            self.board.ask("POST", "/v1/update", fields(cancel=1))

    def _wait_for_the_user(self):
        end = time.monotonic() + USER_S + 30
        while time.monotonic() < end:
            if self.cancelled:
                self.board.ask("POST", "/v1/update", fields(cancel=1))
                raise BoardError("cancelled")
            state = self.board.ask("GET", "/v1/update")["state"]
            if state == "accepted":
                return
            if state != "offered":
                raise BoardError("refused" if state == "refused" else "no_answer")
            self.sleep(ASK_S)
        raise BoardError("no_answer")

    def _wait_for_the_new(self, before):
        end = time.monotonic() + RESTART_S
        while time.monotonic() < end:
            self.sleep(ASK_S)
            try:
                about = self.board.hello()
                if about["boot"] == before:
                    if self.board.ask("GET", "/v1/update")["state"] == "failed":
                        raise BoardError("damaged")
                    continue
                if about["fw"] != self.image.version:
                    raise BoardError("went_back")
                if self.board.ask("GET", "/v1/update")["state"] != "trial":
                    return
                if self.step != "trial":
                    self._go("trial")
            except BoardGone:
                pass                    # it restarts, or joins the network again
        raise BoardError("not_back")
