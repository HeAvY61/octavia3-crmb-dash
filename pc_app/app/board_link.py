"""Keeps the link with the board for the page: finds it, copies the logs, sends a new version.

One thread does everything that needs the network, one thing at a time; the page only leaves
wishes and reads state(). Nothing is asked in the network before the user looks for the board.
"""
import os
import queue
import re
import threading
import time

import board_find
import board_logs
import board_update
from app_info import FIRMWARE_DIR, LOGS_DIR
from board_api import ADDRESS, BoardError, BoardGone

LOOK_S = 3.0                            # between two looks at the board


class Interrupted(Exception):
    """The user wants something else; the copy goes on later from the same place."""


class BoardLink(threading.Thread):
    def __init__(self, logs=LOGS_DIR, firmware=FIRMWARE_DIR, capture=None):
        """capture: live_page.News, when the capture that runs may have the board on the cable."""
        super().__init__(daemon=True)
        self.logs_folder, self.firmware_folder, self.capture = logs, firmware, capture
        self.copier = board_logs.Copier(logs)
        self.wishes = queue.Queue()
        self.board, self.about, self.info = None, {}, {}
        self.link, self.why = "none", ""        # none, searching, found (not paired), ok, lost
        self.update, self.update_error, self.before = None, "", ""
        self._images, self.good, self.bad = {}, [], []

    # ------------------------------------------------------------- the page

    def state(self):
        settings = board_find.load()
        cable = self._cable()
        logs = cable if "by" in cable else {**self.copier.state(), "by": "wifi" if self.link == "ok" else "", **cable}
        u = self.update
        return {
            "link": self.link, "why": str(self.why), "address": settings["address"], "fw": self.about.get("fw", ""),
            "info": self.info, "live": settings["live"],
            "logs": {**logs, "by_itself": settings["copy"]},
            "version": {"files": [[x.version, x.size, board_update.newer(x.version, self.about.get("fw") or "V0")] for x in self.good],
                        "bad": [[name, str(why)] for name, why in self.bad], "before": self.before, "error": str(self.update_error),
                        "step": u.step if u else "", "target": u.image.version if u else "", "sent": u.sent if u else 0, "size": u.image.size if u else 0}}

    def _cable(self):
        """The logs over the cable: {"by": "cable", ...}, {"old": version} or nothing."""
        return self.capture.logs if self.capture else {}

    def command(self, wish):
        """Leaves a wish; False when it is not one."""
        if not isinstance(wish, dict) or len(wish) != 1:
            return False
        (name, value), = wish.items()
        good = {"find": lambda: isinstance(value, str) and (not value or bool(ADDRESS.match(value))),
                "pair": lambda: isinstance(value, str) and bool(re.fullmatch(r"\d{6}", value)),
                "send": lambda: value in [x.version for x in self.good],
                **dict.fromkeys(("live", "copy"), lambda: type(value) is bool),
                **dict.fromkeys(("forget", "copy_now", "folder", "cancel"), lambda: value is True)}
        if name not in good or not good[name]():
            return False
        if name in ("live", "copy"):
            try:
                board_find.save(**wish)
            except OSError as e:
                self.why = e
                return False
        if name == "cancel":
            if self.update:
                self.update.cancelled = True
        elif name == "copy_now" and "by" in self._cable():
            self.capture.ask(wish)
        else:
            self.wishes.put((name, value))
        return True

    # ----------------------------------------------------------- the thread

    def run(self):
        while True:
            self.step(LOOK_S)

    def step(self, wait_s):
        self._look_for_versions()
        try:
            name, value = self.wishes.get(timeout=wait_s) if wait_s else self.wishes.get_nowait()
        except queue.Empty:
            name, value = "", None
        try:
            if name in ("find", "pair", "forget", "folder", "send"):
                getattr(self, "_" + name)(value)
            if self.link in ("ok", "lost") or board_find.load()["key"] and self.link == "none":
                self._look()
                if self.link == "ok":
                    self._copy(name == "copy_now")
        except BoardError as e:
            self._broken(e)
        except OSError as e:
            self.why = e

    def _broken(self, e):
        paired = bool(board_find.load()["key"])
        self.why = e
        if e.word == "key" or not paired and self.about and not isinstance(e, BoardGone):
            self.link = "found"
        else:
            self.link = "lost" if paired else "none"
        if isinstance(e, BoardGone):
            self.board = None

    def _find(self, address):
        self.link, self.why, self.about = "searching", "", {}
        self.board = board_find.find(address)
        self.about = self.board.about
        board_find.save(address=self.board.address)
        self.link = "ok" if self.board.key else "found"

    def _look(self):
        if self.board is None:
            self.board = board_find.find()
        self.info = self.board.status()
        self.about = {**self.board.about, "fw": self.info["fw"]}
        self.copier.files = self.board.files()
        self.link, self.why = "ok", ""

    def _pair(self, code):
        board_find.pair(self.board or board_find.find(), code)
        self.board, self.link = None, "ok"

    def _forget(self, _):
        board_find.forget()
        self.board, self.about, self.info, self.link, self.why = None, {}, {}, "none", ""
        self.copier.files = []

    def _folder(self, _):
        os.makedirs(self.logs_folder, exist_ok=True)
        os.startfile(self.logs_folder)

    # ---------------------------------------------------------------- files

    def _progress(self):
        if not self.wishes.empty():
            raise Interrupted

    def _copy(self, asked):
        if "by" in self._cable():
            return                      # the capture copies them over the cable
        if not asked and not (board_find.load()["copy"] and self.info.get("engine") == "off" and self.copier.may_try()):
            return
        try:
            self.copier.copy(self.board, self._progress)
        except Interrupted:
            pass

    # ------------------------------------------------------------- versions

    def _look_for_versions(self):
        """A file is read again only when it changes."""
        good, bad, seen = [], [], {}
        for path in board_update.files(self.firmware_folder):
            try:
                key = (path, os.path.getmtime(path), os.path.getsize(path))
                if key not in self._images:
                    self._images[key] = self._read(path)
            except OSError:
                continue
            seen[key] = x = self._images[key]
            if isinstance(x, board_update.Image):
                good.append(x)
            else:
                bad.append((os.path.basename(path), x))
        self._images, self.good, self.bad = seen, board_update.newest_first(good), bad

    @staticmethod
    def _read(path):
        try:
            return board_update.Image(path)
        except board_update.BadImage as e:
            return e

    def _send(self, version):
        image = next(x for x in self.good if x.version == version)
        if self.board is None:
            self.board = board_find.find()
        self.before, self.update_error = self.about.get("fw", ""), ""
        self.update = board_update.Update(self.board, image)
        try:
            self.update.run()
        except BoardError as e:
            self.update_error = e
