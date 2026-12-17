"""Copies the logs and the pictures from the card of the board. Nothing is ever deleted there.

A file is written as <name>.<bytes>.part until it is whole, so a broken copy never looks like a
good one and goes on from where it stopped.
"""
import msvcrt
import os
import re

from app_info import LOGS_DIR
from i18n import tr

NAME = re.compile(r"(?:LOG|SHOT)/[A-Za-z0-9][A-Za-z0-9_.-]{0,59}\Z")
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
