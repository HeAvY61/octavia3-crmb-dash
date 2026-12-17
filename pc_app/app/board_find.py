"""Finds the board in the network and remembers it: address, key, what the user chose in the page.

The file is pc_app/board.json. It holds the key, so it is never published and never shown.
"""
import ipaddress
import json
import os
import socket
import threading
import time

from app_info import ROOT_DIR
from board_api import ADDRESS, Board, BoardError, BoardGone

SETTINGS = os.path.join(ROOT_DIR, "board.json")
DEFAULT = "octavia-dash.local"
START = {"address": "", "key": "", "live": True, "copy": True}
PATIENCE_S = 2.0            # Windows refuses the file while the other program (the capture or the page) is just using it
_lock = threading.RLock()   # the threads of this program wait in line


def _patiently(action):
    end = time.monotonic() + PATIENCE_S
    while True:
        try:
            return action()
        except PermissionError:
            if time.monotonic() > end:
                raise
            time.sleep(0.005)


def _read():
    """PermissionError when it stays blocked: that is not the same as a file without a key."""
    def content():
        with open(SETTINGS, encoding="utf-8") as f:
            return f.read()
    try:
        found = json.loads(_patiently(content))
    except (FileNotFoundError, ValueError):
        found = {}
    found = found if isinstance(found, dict) else {}
    return {name: found[name] if type(found.get(name)) is type(value) else value for name, value in START.items()}


def load():
    with _lock:
        try:
            return _read()
        except OSError:
            return dict(START)


def save(**changes):
    """Changes only what is given; the file is replaced whole, so it is never half written."""
    with _lock:
        settings = {**_read(), **changes}
        part = SETTINGS + ".part"
        with open(part, "w", encoding="utf-8") as f:
            json.dump(settings, f)
        _patiently(lambda: os.replace(part, SETTINGS))
    return settings


def is_local(address):
    """The key is used only inside the home network, never with an address from the Internet."""
    m = ADDRESS.match(address)
    if not m:
        return False
    try:
        found = socket.getaddrinfo(m.group(1), None, socket.AF_INET, socket.SOCK_STREAM)
    except (OSError, UnicodeError):
        return False
    return bool(found) and all(ipaddress.ip_address(x[4][0]).is_private for x in found)


def find(address="", timeout=3.0):
    """The board that answers: at the address given, at the last one, by its name. Raises BoardGone."""
    settings = load()
    last = None
    for where in dict.fromkeys(x for x in ([address] if address else [settings["address"], DEFAULT]) if x):
        if not is_local(where):
            continue
        board = Board(where, settings["key"] or None, timeout)
        try:
            board.about = board.hello()
            board.timeout = 5.0
            return board
        except BoardError as e:
            last = e
    raise last or BoardGone("not found")


def pair(board, code):
    """Asks for the key and keeps it, with the address at which the board was found."""
    save(key=board.pair(code), address=board.address)


def forget():
    save(key="", address="")
