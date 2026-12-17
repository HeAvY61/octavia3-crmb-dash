"""The black window of the capture (--console): the keys, the status line; and what to do when no data comes."""
import msvcrt
import shutil
import time

from i18n import tr

KEYS = {"1": "gear 1", "2": "gear 2", "3": "gear 3", "4": "gear 4", "5": "gear 5", "6": "gear 6", "0": "gear 0 neutral",
        "b": "Bosch session", "s": "standard session", "v": "VCDS connected", "o": "engine stopped", "p": "engine started",
        " ": "marker"}

HELP = """
  Keys:   1-6 gear           0 neutral         SPACE marker
          p engine started   o engine stopped  v VCDS connected
          s standard session b Bosch session
          n write a note, then Enter (example: angle 12.1)
          q stop (press it twice)

  The line below: "bad" and "lost" = lines lost on the way to the PC;
  "board USB / SD / CAN" = what the board dropped or lost. Good = 0 everywhere.
"""


def status_line(c, rate, t0):
    s = int(time.monotonic() - t0)

    def count(name):
        v = c.board.get(name, "?")
        return v if v.isdigit() else "?"
    clock = "%d:%02d:%02d " % (s // 3600, s // 60 % 60, s % 60)
    if not c.connected:
        return clock + tr("{status}, frames {n}", status=c.status, n=c.frames)
    # Fits in 79 columns: the losses must always be seen.
    return clock + tr("frames {n} ({rate}/s) | bad {bad} lost {lost} | board USB {usb} SD {sd} CAN {can} | sent {sent}",
                      n=c.frames, rate=rate, bad=c.bad, lost=c.lost, usb=count("usb_drop"), sd=count("sd_drop"),
                      can=count("twai_lost"), sent=c.sent)


def advice(c, seconds):
    if not c.connected or seconds < 10 or c.frames:
        return None
    if not c.bytes:
        return tr("The port is open, but the board sends nothing. Start the CAN capture on the board (V12.4 or newer).")
    if not c.info and not c.board:
        return tr("Text is coming, but not a CAN capture. Does the board have V12.4 or newer, with the capture started?")
    return tr("The board works, but sees no CAN frames: the ignition, the CAN_H/CAN_L wires, 120 ohm on OFF.")


class Keyboard:
    """What every key does. press() returns the text to show, or None."""

    def __init__(self, recorder):
        self.recorder, self.typed, self.note_at = recorder, None, 0.0
        self.q_at, self.done = None, False

    def _type(self, k):
        if k in ("\r", "\n"):
            text, self.typed = self.typed.strip(), None
            if text:
                return self._note(text, self.note_at)
        elif k == "\x1b":
            self.typed = None
        elif k == "\b":
            self.typed = self.typed[:-1]
        elif k.isprintable() and len(self.typed) < 200:
            self.typed += k
        return None

    def _note(self, text, at=None):
        self.recorder.note(text, at)
        return tr("  note: {text}", text=text)

    def press(self, k):
        if self.typed is not None:
            return self._type(k)
        k = k.lower()
        if k == "n":
            self.typed, self.note_at = "", self.recorder.time()     # the time of this key, not that of Enter
        elif k == "q":
            if self.q_at is not None and time.monotonic() - self.q_at < 3:
                self.done = True
                return None
            self.q_at = time.monotonic()
            return tr("  Press q once more to stop.")
        elif k in KEYS:
            return self._note(tr(KEYS[k]))
        return None


def _above(text):
    """Writes a line above the status line."""
    print("\r" + " " * (shutil.get_terminal_size().columns - 1) + "\r" + text)


def problem(c, seconds):
    """What the user must do for the data to come; empty when all is well."""
    return (advice(c, seconds) or "") if c.connected else c.status


def watch(recorder, seconds=None, page=None, logs=None):
    """Shows the capture until q is pressed twice, the page is closed, the time is over or the recorder stops."""
    print(tr(HELP))
    start, keyboard = time.monotonic(), Keyboard(recorder)
    last, last_frames, rate, last_advice = start, 0, 0, None
    while recorder.is_alive():
        while msvcrt.kbhit():
            k = msvcrt.getwch()
            if k in ("\x00", "\xe0"):
                msvcrt.getwch()
                continue
            message = keyboard.press(k)
            if message:
                _above(message)
            if keyboard.done:
                return
        now = time.monotonic()
        if seconds is not None and now - start > seconds or page and page.closed:
            return
        if now - last >= 1:
            rate = int((recorder.c.frames - last_frames) / (now - last))
            last, last_frames = now, recorder.c.frames
            text = advice(recorder.c, now - start)
            if text and text != last_advice:
                _above(tr("  WARNING: ") + text)
            last_advice = text
            if page:
                page.tell(problem(recorder.c, now - start), logs=logs.state() if logs else None)
        width = shutil.get_terminal_size().columns - 1
        typed = keyboard.typed
        text = (tr("note> ") + typed)[-width:] if typed is not None else status_line(recorder.c, rate, start)[:width]
        print("\r" + text.ljust(width), end="", flush=True)
        time.sleep(0.1)


def wait_for_key(text, or_until=lambda: False):
    while msvcrt.kbhit():
        msvcrt.getwch()                 # keys left over, for example one more q
    print(text)
    while not or_until():
        if msvcrt.kbhit():
            msvcrt.getwch()
            return
        time.sleep(0.1)
