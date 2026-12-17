"""Follows the capture file while it grows, for the live page."""
import csv
import glob
import os
import threading
import time
from datetime import datetime

import can_format as cf
from live import Model, notes_path, read_notes
from page_state import page_state


OLD_NAME = "captura_*.log"          # up to version 3.2


def newest_capture(folder):
    found = [x for name in ("capture_*.log", OLD_NAME) for x in glob.glob(os.path.join(folder, name))]
    return max(found, key=os.path.getmtime) if found else None


class Follower(threading.Thread):
    """Reads what is added to the file. Without a fixed file it moves by itself to a newer capture."""

    def __init__(self, folder, file=None):
        super().__init__(daemon=True)
        self.folder, self.fixed, self.path = folder, file, None
        self.lock = threading.Lock()
        self.model, self.f, self._rest = Model(), None, b""
        self.searched_at = 0.0
        self.grown_at, self._reached_end = time.time(), False

    def _choose_file(self):
        now = time.monotonic()
        if self.path is not None and (self.fixed or now - self.searched_at <= 2):
            return
        self.searched_at = now
        new = self.fixed or newest_capture(self.folder)
        if new and new != self.path and os.path.exists(new):
            if self.f:
                self.f.close()
            with self.lock:
                self.model, self._rest = Model(read_notes(new)), b""
                self.path, self.f, self._reached_end = new, open(new, "rb"), False

    def step(self):
        """Returns True when something was read."""
        self._choose_file()
        b = self.f.read(1 << 18) if self.f else b""
        if not b:
            self._reached_end = True
            return False
        # What was in the file before counts with the time of the file: an old capture is not running.
        self.grown_at = time.time() if self._reached_end else os.path.getmtime(self.path)
        lines = (self._rest + b).split(b"\n")
        self._rest = lines.pop()[-cf.LINE_MAX:]
        with self.lock:
            for line in lines:
                self.model.line(line.rstrip(b"\r"))
        return True

    def run(self):
        while True:
            try:
                if not self.step():
                    time.sleep(0.2)
            except OSError:
                time.sleep(1)

    # ------------------------------------------------------------- the page

    def age(self):
        """Seconds since something was added to the file."""
        return round(time.time() - self.grown_at, 1)

    def state(self, minutes=10):
        """Everything the page shows."""
        with self.lock:
            return page_state(self.model, os.path.basename(self.path or ""), self.age(), minutes)

    def write_note(self, text):
        text = " ".join(text.replace(";", ",").split())[:200]
        if not text or not self.path:
            return False
        now = datetime.now()
        with self.lock:
            with open(notes_path(self.path), "a", encoding="utf-8", newline="") as f:
                csv.writer(f, delimiter=";", lineterminator="\n").writerow((now.isoformat(timespec="milliseconds"), text))
            self.model.note(cf.to_seconds(now.isoformat()), text)
        return True
