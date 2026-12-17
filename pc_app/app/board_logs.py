"""Copies the logs and the pictures from the card of the board. Nothing is ever deleted there.

A file is written as <name>.<bytes>.part until it is whole, so a broken copy never looks like a
good one and goes on from where it stopped.
"""
import msvcrt
import os
import re
import time

from app_info import LOGS_DIR
from board_api import BoardError, BoardGone
from i18n import tr

NAME = re.compile(r"(?:LOG|SHOT)/[A-Za-z0-9][A-Za-z0-9_.-]{0,59}\Z")
AGAIN_S = 60.0          # after a copy that failed
FILES_SHOWN = 4
BY_ITSELF = ("log", "events", "shot")           # the raw CAN captures only when asked: up to 256 MB each


def wanted(files, kinds=BY_ITSELF):
    """The new ones, the newest first; not the one being written."""
    new = [f for f in files if f["kind"] in kinds and not f["copied"] and not f["busy"] and NAME.match(f["name"])]
    return sorted(new, key=lambda f: f["name"], reverse=True)


def _same(a, b):
    with open(a, "rb") as x, open(b, "rb") as y:
        while True:
            p, q = x.read(1 << 20), y.read(1 << 20)
            if p != q:
                return False
            if not p:
                return True


def _finish(part, path):
    """The same name can come back with another content, after the card was emptied: both are kept."""
    base, ending = os.path.splitext(path)
    n = 1
    while os.path.exists(path):
        if _same(part, path):
            os.remove(part)
            return path
        n += 1
        path = "%s_%d%s" % (base, n, ending)
    os.rename(part, path)
    return path


def _only_one(f):
    """The page and the command line must not write the same file. The lock is past its end and goes with it."""
    f.seek(1 << 40)
    try:
        msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
    except OSError:
        raise OSError(tr("another program is already copying this file")) from None
    finally:
        f.seek(0, os.SEEK_END)


def copy_file(board, file, folder=LOGS_DIR, progress=lambda done: None):
    """Returns the path on the PC. BoardError: what was copied stays for the next time."""
    name, size = file["name"], file["bytes"]
    path = os.path.join(folder, *name.split("/"))
    part = "%s.%d.part" % (path, size)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(part, "ab") as f:
        done = f.seek(0, os.SEEK_END)
        _only_one(f)
        if done > size:
            f.truncate(0)
            done = 0
        for data in board.file(name, done):
            f.write(data)
            done += len(data)
            progress(done)
        f.flush()
        os.fsync(f.fileno())
    if done != size:
        os.remove(part)
        raise OSError("%s: %d bytes instead of %d" % (name, done, size))
    path = _finish(part, path)
    board.copied(name, size)
    return path


def copy_new(board, folder=LOGS_DIR, kinds=BY_ITSELF, progress=lambda file, done: None):
    """Copies everything that is new; returns the paths."""
    return [copy_file(board, f, folder, lambda done, f=f: progress(f, done)) for f in wanted(board.files(), kinds)]


class Copier:
    """The new logs of the card, seen and copied; over Wi-Fi (board_link.py) or over the cable (cable.py)."""

    def __init__(self, folder=LOGS_DIR):
        self.folder, self.files = folder, []
        self.now, self.done, self.copied, self.waits = "", 0, 0, False      # waits: the engine is running
        self.error, self.look_error, self._failed_at = "", "", float("-inf")

    def state(self):
        new = wanted(self.files)
        return {"new": len(new), "bytes": sum(f["bytes"] for f in new), "first": [[f["name"], f["bytes"]] for f in new[:FILES_SHOWN]],
                "now": self.now, "done": self.done, "copied": self.copied, "waits": self.waits, "error": str(self.error or self.look_error)}

    def may_try(self):
        return time.monotonic() - self._failed_at >= AGAIN_S

    def copy(self, board, progress=lambda: None):
        """Everything that is new. progress may raise, to stop here; the copy goes on later from the same place."""
        def went(done):
            self.done = done
            progress()
        try:
            for f in wanted(self.files):
                self.now, self.done = f["name"], 0
                copy_file(board, f, self.folder, went)
                self.copied += 1
                self.waits, f["copied"] = False, True
            self.error = ""
        except (BoardError, OSError) as e:
            self.waits = getattr(e, "word", "") == "engine"
            if self.waits:              # nothing is wrong: it goes on when the engine stops
                self.error = ""
                return
            self.error, self._failed_at = e, time.monotonic()
            if isinstance(e, BoardGone):
                raise
        finally:
            self.now = ""
