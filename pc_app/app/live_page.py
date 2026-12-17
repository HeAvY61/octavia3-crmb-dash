"""The live page, seen from the capture: starts it, tells it what happens, knows when it was closed.

The page is another process, which only reads the file: it cannot harm the capture. What is not in
the file (why the board is not there, a full disk, the logs copied over the cable) goes to it as lines of
JSON. The page answers the same way with one wish, copy_now: the capture has the port.
"""
import json
import os
import subprocess
import sys
import threading

import i18n
from app_info import APP_DIR
from window import HIDDEN

COPY_NOW = b'{"copy_now": true}'


class LivePage:
    """On the side of the capture."""

    def __init__(self, capture, hidden=False, copy_now=lambda: None):
        self.process = subprocess.Popen(
            [sys.executable, "-B", os.path.join(APP_DIR, "panel.py"), "--lang", i18n.language(), "--from-capture",
             *[HIDDEN] * hidden, "--file", capture],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        threading.Thread(target=self._listen, args=(self.process.stdout, copy_now), daemon=True).start()

    @staticmethod
    def _listen(lines, copy_now):
        for line in lines:
            if line.strip() == COPY_NOW:
                copy_now()

    @property
    def closed(self):
        """The user closed the window."""
        return self.process.poll() == 0

    @property
    def broken(self):
        return self.process.poll() not in (None, 0)

    def tell(self, text, bad=False, logs=None):
        try:
            self.process.stdin.write(json.dumps({"text": text, "bad": bad, "logs": logs or {}}).encode() + b"\n")
            self.process.stdin.flush()
        except (OSError, ValueError):
            pass                        # it has just been closed


class News(threading.Thread):
    """On the side of the page: the last thing told by the capture."""

    def __init__(self, descriptor):
        super().__init__(daemon=True)
        # Without a buffer: Python cannot end cleanly while a thread waits inside a buffered read.
        self.source = open(descriptor, "rb", buffering=0)
        self.last, self.logs, self.ended = {"text": "", "bad": False}, {}, False

    def run(self):
        for line in self.source:
            last = json.loads(line)
            self.logs = last.pop("logs", {})
            self.last = last
        self.logs, self.ended = {}, True

    @staticmethod
    def ask(wish):
        """A wish for the capture."""
        try:
            print(json.dumps(wish), flush=True)
        except (OSError, ValueError):
            pass                        # the capture has just stopped

    def state(self):
        if self.ended and not self.last["bad"]:
            return {"text": i18n.tr("The capture was stopped. What was recorded is saved."), "bad": False}
        return self.last
