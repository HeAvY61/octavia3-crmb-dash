"""The board from the command line, over Wi-Fi: for scripts and for an assistant that sends a new version.

  python board.py status
  python board.py find [address]         looks for it in the network and remembers the address
  python board.py pair 123456            the code from the board: Connection, then PC
  python board.py logs [--raw]           copies what is new from the card; --raw: the CAN captures too
  python board.py send newest            or a version (V13.7), or a .bin file
  python board.py forget

A new version is installed only after somebody presses "Install" on the board's screen. With --json
every line is a JSON object. It ends with 0 = done, 1 = failed, 3 = no board, 4 = not paired, 5 = the board refused.
"""
import argparse
import json
import os
import sys

import board_find
import board_logs
import board_update
import i18n
from app_info import FIRMWARE_DIR, LOGS_DIR
from board_api import BoardError, BoardGone
from i18n import tr

DONE, FAILED, NOT_FOUND, NOT_PAIRED, REFUSED = 0, 1, 3, 4, 5
STEPS = {"confirm": "press Install on the board's screen", "send": "sending", "write": "the board writes it, with its screen dark", "restart": "the board restarts",
         "trial": "the board tries the new version", "done": "the new version works"}


class Failed(Exception):
    pass


def choose_image(what, folder):
    """newest, a version or a path."""
    if what.lower().endswith(".bin"):
        return board_update.Image(what)
    good, _ = board_update.versions(folder)
    for image in good:
        if what == "newest" or image.version.upper() == what.upper():
            return image
    raise Failed(tr("{version} is not in {folder}", version=what, folder=folder))


class Output:
    def __init__(self, as_json):
        self.as_json = as_json

    def say(self, text, **data):
        print(json.dumps(data, ensure_ascii=False) if self.as_json else text)


def status(board, a, out):
    s = board.status()
    card = s.get("card", {})
    out.say(tr("{version}, engine {engine}, signal {rssi} dBm, card {state}, {free} of {total} MB free, memory {heap} bytes",
               version=s.get("fw"), engine=s.get("engine"), rssi=s.get("rssi"), state=card.get("state"), free=card.get("free_mb"),
               total=card.get("total_mb"), heap=s.get("heap_free")), address=board.address, **s)


def logs(board, a, out):
    kinds = board_logs.BY_ITSELF + (("capture",) if a.raw else ())
    paths = board_logs.copy_new(board, LOGS_DIR, kinds)
    out.say(tr("{n} files copied to {folder}", n=len(paths), folder=LOGS_DIR), copied=paths)


def send(board, a, out):
    image, shown = choose_image(a.version, FIRMWARE_DIR), [None]

    def changed(update):
        percent = update.sent * 100 // image.size // 10 * 10
        now = (update.step, percent if update.step == "send" else 0)
        if now != shown[0]:
            shown[0] = now
            text = tr(STEPS[update.step]) + (" %d%%" % percent if update.step == "send" else "")
            out.say(text, step=update.step, percent=percent)
    out.say("%s -> %s" % (board.about.get("fw"), image.version), step="announce", version=image.version, before=board.about.get("fw"))
    update = board_update.Update(board, image, changed)
    try:
        update.run()
    except KeyboardInterrupt:
        update.cancel()
        raise


def arguments(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    more = argparse.ArgumentParser(add_help=False)
    more.add_argument("--json", action="store_true")
    more.add_argument("--address", default="", help="otherwise the remembered one, then " + board_find.DEFAULT)
    i18n.add_argument(more)
    sub = ap.add_subparsers(dest="command", required=True)
    for name in ("status", "forget"):
        sub.add_parser(name, parents=[more])
    sub.add_parser("find", parents=[more]).add_argument("where", nargs="?", default="")
    sub.add_parser("pair", parents=[more]).add_argument("code")
    sub.add_parser("logs", parents=[more]).add_argument("--raw", action="store_true")
    sub.add_parser("send", parents=[more]).add_argument("version")
    return ap.parse_args(argv)


def run(a, out):
    if a.command == "forget":
        board_find.forget()
        return out.say(tr("forgotten"), forgotten=True)
    board = board_find.find(a.address or getattr(a, "where", ""))
    if a.command == "find":
        board_find.save(address=board.address)
        return out.say("%s: %s" % (board.address, board.about.get("fw")), address=board.address, **board.about)
    if a.command == "pair":
        board_find.pair(board, a.code)
        return out.say(tr("paired"), paired=True)
    return {"status": status, "logs": logs, "send": send}[a.command](board, a, out)


def main(argv=None):
    i18n.prepare_output()
    a = arguments(argv)
    i18n.choose(a.lang)
    out = Output(a.json)
    try:
        run(a, out)
        return DONE
    except BoardGone as e:
        out.say(str(e), error=e.word)
        return NOT_FOUND
    except BoardError as e:
        out.say(str(e), error=e.word)
        return NOT_PAIRED if e.word == "key" else REFUSED
    except (Failed, board_update.BadImage, OSError) as e:
        out.say(str(e), error="failed", why=str(e))
        return FAILED


if __name__ == "__main__":
    sys.exit(main())
