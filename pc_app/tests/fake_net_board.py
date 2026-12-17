"""A board in the network, on 127.0.0.1, with the faults the tests need. Nothing here reaches the real one."""
import hashlib
import hmac
import json
import socket
import struct
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from fake_board import Board

import board_api

PAIRED = "5a" * 32


def image(version="V13.7", board="ws-s3-lcd-5b", chip=9, size=70000):
    """A .bin with the format of Espressif, filled with nothing."""
    head = bytes([0xE9, 1, 2, 0x4F]) + bytes(8) + struct.pack("<H", chip) + bytes(9) + b"\1"
    inside = (b"\0OCTAVIA3-DASH;board=%s;version=%s;\0" % (board.encode(), version.encode())).ljust(size, b"\x11")
    check = 0xEF
    for x in inside:
        check ^= x
    b = head + struct.pack("<II", 0x3C000020, size) + inside
    b += bytes(15 - len(b) % 16) + bytes([check])
    return b + hashlib.sha256(b).digest()


def kind(name):
    return "shot" if name.startswith("SHOT") else "capture" if "/CAN_" in name else "events" if "_EV" in name else "log"


class Server(ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, *a):                         # a PC that leaves is not an error
        pass


class NetBoard:
    """What the board knows; the tests change it while it runs."""

    def __init__(self, files=None, port=0):
        self.boot, self.fw, self.key, self.last = "1234ABCD", "V13.6", PAIRED, 0
        self.code, self.tries = None, 0
        self.engine = "off"
        self.files = dict(files or {})                  # name -> bytes
        self.busy, self.copied = set(), {}
        self.update, self.received = {"state": "none"}, b""
        self.answer_lost = self.write_fails = False     # after a whole program was received
        self.records = None                             # a Board from fake_board.py, or the default one
        self.asked, self.lock = [], threading.Lock()
        # Defects.
        self.cut_after = self.card_error_after = None   # breaks a file after this many blocks
        self.damage = False                             # one wrong byte on the way
        self.comes_back = self.new_version_works = True
        self.live_s = 0.0                               # how long live stays open and silent
        self.block = 4096
        owner = self

        class Request(BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def do_GET(self):
                Answer(owner, self).give()

            do_POST = do_PUT = do_GET

        self.server = Server(("127.0.0.1", port), Request)
        self.address = "127.0.0.1:%d" % self.server.server_port
        threading.Thread(target=self.server.serve_forever, args=(0.05,), daemon=True).start()

    def close(self):
        self.server.shutdown()
        self.server.server_close()

    def restart(self, fw=None):
        self.boot = "%08X" % (int(self.boot, 16) + 1)
        self.fw, self.last = fw or self.fw, 0


class Answer:
    """The answer to one request."""

    def __init__(self, net, request):
        self.net, self.r, self.method = net, request, request.command
        self.path, _, self.query = request.path.partition("?")

    def say(self, code, **data):
        self._head(code, "application/json")
        self.r.wfile.write(json.dumps(data).encode())

    def _head(self, code, what):
        self.r.send_response(code)
        self.r.send_header("Content-Type", what)
        self.r.end_headers()

    def _wrong_signature(self, digest):
        net, count = self.net, self.r.headers.get("X-Dash-Count", "")
        if not net.key or not count.isdigit():
            return "key"
        good = board_api.sign(net.key, self.method, self.r.path, net.boot, int(count), digest)
        if not hmac.compare_digest(good, self.r.headers.get("X-Dash-Sign", "")):
            return "key"
        with net.lock:
            if int(count) <= net.last:
                return "count"
            net.last = int(count)
        return None

    def give(self):
        net = self.net
        net.asked.append("%s %s" % (self.method, self.path))
        size = int(self.r.headers.get("Content-Length") or 0)
        if self.method == "PUT":
            return self.program(size)
        body = self.r.rfile.read(size)
        self.given = dict(x.split("=", 1) for x in body.decode().split(";") if "=" in x)
        open_to_all = {("GET", "/v1/hello"): self.hello, ("POST", "/v1/pair"): self.pair}
        signed = {("GET", "/v1/status"): self.status, ("GET", "/v1/logs"): self.logs, ("GET", "/v1/live"): self.live,
                  ("GET", "/v1/update"): lambda: self.say(200, **net.update), ("POST", "/v1/update"): self.offer}
        what = self.method, self.path
        if what in open_to_all:
            return open_to_all[what]()
        wrong = self._wrong_signature(hashlib.sha256(body).hexdigest())
        if wrong:
            return self.say(401, error=wrong, last=net.last)
        if what in signed:
            return signed[what]()
        name = self.path.removeprefix("/v1/logs/")
        if name != self.path and self.method == "GET":
            return self.file(name)
        if name != self.path and name.endswith("/copied"):
            return self.mark(name.removesuffix("/copied"))
        return self.say(404, error="unknown")

    # ------------------------------------------------------------ requests

    def hello(self):
        n = self.net
        self.say(200, name="octavia-dash", api=1, fw=n.fw, board="ws-s3-lcd-5b", boot=n.boot, pairing=n.code is not None, paired=bool(n.key))

    def pair(self):
        n = self.net
        if n.code is None:
            return self.say(403, error="closed")
        if self.given.get("code") != n.code:
            n.tries += 1
            n.code = None if n.tries >= 5 else n.code
            return self.say(403, error="code")
        n.code, n.key = None, "c3" * 32
        return self.say(200, key=n.key)

    def status(self):
        self.say(200, fw=self.net.fw, uptime_s=100, engine=self.net.engine, rssi=-55, heap_free=120000, heap_min=90000, psram_free=4000000,
                 can={"rx": 10, "lost": 0, "errors": 0}, card={"state": "ready", "free_mb": 28000, "total_mb": 30000},
                 live={"on": False, "dropped": 0}, clock="net", crash=False)

    def logs(self):
        n = self.net
        self.say(200, files=[{"name": name, "kind": kind(name), "bytes": len(b), "busy": name in n.busy, "copied": n.copied.get(name) == len(b)}
                             for name, b in n.files.items()])

    def file(self, name):
        n, data = self.net, self.net.files.get(name)
        if data is None or name in n.busy or n.engine != "off":
            return self.say(409, error="file" if data is None else "engine" if n.engine != "off" else "busy")
        start = int(self.query.removeprefix("from=") or 0)
        self._head(200, "application/octet-stream")
        write = self.r.wfile.write
        for i, at in enumerate(range(start, len(data), n.block)):
            if i == n.cut_after:
                return None
            if i == n.card_error_after:
                return write(struct.pack("<I", board_api.CARD_ERROR))
            b = board_api.block(data[at:at + n.block])
            if n.damage:
                b, n.damage = b[:10] + bytes([b[10] ^ 1]) + b[11:], False
            write(b)
        return write(struct.pack("<II", 0, len(data) - start))

    def mark(self, name):
        n = self.net
        if self.given.get("bytes") != str(len(n.files.get(name, b"?" * 10 ** 6))):
            return self.say(409, error="size")
        n.copied[name] = len(n.files[name])
        return self.say(200, ok=True)

    def live(self):
        b = self.net.records
        if b is None:
            b = Board()
            for _ in range(200):
                b.ask("22F40C")
                b.answer("62F40C0C0A")
        self._head(200, "application/octet-stream")
        for line in b.b:
            self.r.wfile.write(line)
        time.sleep(self.net.live_s)

    def offer(self):
        n = self.net
        if "cancel" in self.given:
            n.update = {"state": "none"}
            return self.say(200, ok=True)
        if self.given.get("board") != "ws-s3-lcd-5b" or n.engine != "off":
            return self.say(409, error="engine" if n.engine != "off" else "board")
        n.update = {"state": "offered", **self.given}
        return self.say(200, **n.update)

    def program(self, size):
        n = self.net
        if n.update["state"] != "accepted":
            self.r.rfile.read(size)                     # the server of the board does the same
            return self.say(409, error="confirm")
        if self._wrong_signature(n.update["sha256"]) or size != int(n.update["bytes"]):
            return self.say(401, error="key")
        n.received = self.r.rfile.read(size)
        if hashlib.sha256(n.received).hexdigest() != n.update["sha256"]:
            n.update = {"state": "failed"}
            return self.say(409, error="damaged")
        if n.write_fails:
            n.update = {"state": "failed"}
        if n.answer_lost:
            self.r.connection.close()
        elif n.write_fails:
            return self.say(409, error="damaged")
        else:
            self.say(200, ok=True)
        if n.write_fails:
            return None
        if not n.comes_back:
            return threading.Thread(target=n.close, daemon=True).start()
        new, n.update = n.update["version"], {"state": "trial" if n.new_version_works else "none"}
        n.restart(new if n.new_version_works else None)
        return threading.Timer(0.3, lambda: n.update.update(state="none")).start()


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]
