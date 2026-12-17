"""The start of the application: records what the board sends over USB or Wi-Fi and opens the live page.

Only the page stays on the screen; closing it stops the capture too. With --console the black window
stays, with its keys.

  python capture.py                      the cable (COM3), otherwise Wi-Fi
  python capture.py --port COM5          only this port
  python capture.py --port WIFI          only Wi-Fi
  python capture.py --simulate file.log  a trial without the board (opens no port)
  python capture.py --console            with the black window, the status line and the keys
  python capture.py --no-panel           without the page with the live values
"""
import argparse
import ctypes
import os
import sys
import threading
import time
from datetime import datetime

import console
import i18n
import network_port
import window
from app_info import CAPTURES_DIR, VERSION
from cable import CableLogs
from i18n import tr
from live_page import LivePage
from recorder import Recorder
from serial_port import SimulatedPort, WindowsPort, list_ports

CABLE = "COM3"
TOO_SOON_S = 10         # a page that breaks faster than this is not started again


def new_path(folder):
    os.makedirs(folder, exist_ok=True)
    base = os.path.join(folder, "capture_" + datetime.now().strftime("%Y%m%d_%H%M%S"))
    path, n = base + ".log", 1
    while os.path.exists(path):
        n += 1
        path = "%s_%d.log" % (base, n)
    return path


def start_page(capture, copy_now=lambda: None):
    try:
        return LivePage(capture, copy_now=copy_now)
    except OSError as e:
        print(tr("The live page did not start ({why}). The capture works without it.", why=e))
        return None


def close_page(page):
    """After the capture the page can still be read, until its window is closed or a key is pressed here."""
    if page is not None and not page.closed:
        page.process.stdin.close()
        console.wait_for_key(tr("\nThe live page can still be read. Close its window, or press any key here to stop it."), lambda: page.closed)
        page.process.terminate()


def follow_page(recorder, path, lang, logs):
    """Without the black window: the capture runs until the page is closed."""
    page, start = LivePage(path, True, logs.copy_now), time.monotonic()
    started = start
    while not page.closed:
        now = time.monotonic()
        if page.broken:
            if now - started < TOO_SOON_S:
                raise RuntimeError(tr("the live page does not start; try START.bat --console"))
            page, started = LivePage(path, True, logs.copy_now), now
        i18n.choose(lang)               # the page may have changed it
        if recorder.error:
            page.tell(tr("THE CAPTURE STOPPED BY ITSELF: {why}", why=recorder.error), True)
        else:
            page.tell(console.problem(recorder.c, now - start), logs=logs.state())
        time.sleep(0.5)


def arguments(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", default="AUTO", help="COM3, COM5..., WIFI or AUTO: the cable if it is there, otherwise Wi-Fi")
    ap.add_argument("--folder", "--dosar", default=CAPTURES_DIR, help="where the capture is saved")
    ap.add_argument("--simulate", "--simulare", metavar="FILE", help="replays a file; opens no port")
    ap.add_argument("--seconds", "--durata", type=float, help="stops by itself after this many seconds")
    ap.add_argument("--no-panel", "--fara-panou", action="store_true", help="without the page with the live values")
    ap.add_argument("--console", "--consola", action="store_true", help="with the black window, the status line and the keys")
    ap.add_argument(window.HIDDEN, action="store_true", help=argparse.SUPPRESS)
    i18n.add_argument(ap)
    a = ap.parse_args(argv)
    a.port = a.port.upper()
    if not a.simulate and a.port not in ("AUTO", network_port.NAME) and not (a.port.startswith("COM") and a.port[3:].isdigit()):
        ap.error("unknown port: " + a.port)
    return a


def main(argv=None):
    i18n.prepare_output()
    a = arguments(argv)
    i18n.choose(a.lang)
    only_page = not (a.console or a.simulate or a.no_panel or a.seconds)
    if only_page and not a.hidden:
        window.start_hidden(__file__, sys.argv[1:] if argv is None else argv)
        return 0
    if a.simulate:
        name, open_port = "SIMULATION", lambda: SimulatedPort(a.simulate)
    else:
        ways = {"AUTO": lambda: network_port.open_any(CABLE), network_port.NAME: network_port.NetworkPort}
        name, open_port = a.port, ways.get(a.port, lambda: WindowsPort(a.port))
        print(tr("Ports seen by Windows: {ports}", ports=", ".join(list_ports()) or tr("none")))
    path = new_path(a.folder)
    recorder = Recorder(open_port, path, name)
    print(tr("Octavia3 PC {version}\nPort: {port}\nFile: {path}", version=VERSION, port=name, path=path))
    # The PC does not fall asleep while the capture runs (undone by itself at the end).
    ctypes.windll.kernel32.SetThreadExecutionState(ctypes.c_uint(0x80000001))
    recorder.start()
    threading.Thread(target=recorder.flush_to_disk, daemon=True).start()
    logs = CableLogs(recorder)
    logs.start()
    page = None
    try:
        if a.hidden:
            follow_page(recorder, path, a.lang, logs)
        else:
            page = None if a.simulate or a.no_panel else start_page(path, logs.copy_now)
            console.watch(recorder, a.seconds, page, logs)
    except KeyboardInterrupt:
        pass
    finally:
        recorder.stop.set()
        recorder.join(3)
    c = recorder.c
    print(tr("\n\nSaved: {path}\nFrames: {n}, bad: {bad}, lost: {lost}, disconnections: {off}",
             path=path, n=c.frames, bad=c.bad, lost=c.lost, off=c.disconnections))
    if recorder.error:
        print(tr("THE CAPTURE STOPPED BY ITSELF: {why}", why=recorder.error))
    if not a.hidden:
        close_page(page)
    return 1 if recorder.error else 0


if __name__ == "__main__":
    sys.exit(window.run(main))
