"""The live page, seen from the capture: starts it, tells it what happens, knows when it was closed.

The page is another process, which only reads the file: it cannot harm the capture. What is not in
the file (why the board is not there, a full disk) goes to it as lines of JSON.
"""
import json
import os
import subprocess
import sys
import threading

import i18n
from app_info import APP_DIR
from window import HIDDEN


class LivePage:
    """On the side of the capture."""

    def __init__(self, capture, hidden=False):
        self.process = subprocess.Popen(
            [sys.executable, "-B", os.path.join(APP_DIR, "panel.py"), "--lang", i18n.language(), "--from-capture",
             *[HIDDEN] * hidden, "--file", capture],
            stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    @property
    def closed(self):
        """The user closed the window."""
        return self.process.poll() == 0

    @property
    def broken(self):
        return self.process.poll() not in (None, 0)

    def tell(self, text, bad=False):
        try:
            self.process.stdin.write(json.dumps({"text": text, "bad": bad}).encode() + b"\n")
            self.process.stdin.flush()
        except (OSError, ValueError):
            pass                        # it has just been closed


class News(threading.Thread):
    """On the side of the page: the last thing told by the capture."""

    def __init__(self, descriptor):
        super().__init__(daemon=True)
        # Without a buffer: Python cannot end cleanly while a thread waits inside a buffered read.
        self.source = open(descriptor, "rb", buffering=0)
        self.last, self.ended = {"text": "", "bad": False}, False

    def run(self):
        for line in self.source:
            self.last = json.loads(line)
        self.ended = True

    def state(self):
        if self.ended and not self.last["bad"]:
            return {"text": i18n.tr("The capture was stopped. What was recorded is saved."), "bad": False}
        return self.last
