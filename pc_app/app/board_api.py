"""What the PC asks the board over Wi-Fi: docs/NETWORK_EN.md. Only the standard library.

Every request but two is signed with the key received when the PC was paired. The signature covers
a number chosen by the board at each start and a counter, so a request cannot be used twice.
"""
import binascii
import hashlib
import hmac
import http.client
import json
import re
import struct
import threading
import time

from i18n import Text

NAME = "octavia-dash"
API = 1
EMPTY = hashlib.sha256(b"").hexdigest()
JSON_MAX = 1 << 20
BLOCK_MAX = 1 << 16
CARD_ERROR = 0xFFFFFFFF
ADDRESS = re.compile(r"([A-Za-z0-9](?:[A-Za-z0-9.-]{0,60}[A-Za-z0-9])?)(?::(\d{1,5}))?\Z")


# The words the board or this PC can give as a reason, as shown to the user.
WHY = {
    "cable": Text("the board stopped answering over the cable"),
    "gone": Text("the board does not answer; is it on and in the same network?"),
    "api": Text("the board speaks another version of this language; update the PC application"),
    "key": Text("the board does not know this PC; pair it again"),
    "count": Text("another program on this PC is asking at the same time; try again"),
    "closed": Text("open the pairing on the board first: Connection, then PC"),
    "code": Text("wrong code"),
    "engine": Text("the engine is running; this is done only with the engine stopped"),
    "busy": Text("the file is still being written"),
    "file": Text("the file is not on the card any more"),
    "card": Text("the card could not be read"),
    "size": Text("the file changed meanwhile"),
    "board": Text("this version is for another board"),
    "confirm": Text("nobody pressed Install on the board"),
    "off": Text("live is turned off on the board"),
    "taken": Text("the board is busy with something else; try again"),
    "large": Text("the version is too large"),
    "refused": Text("refused on the board"),
    "no_answer": Text("nobody pressed Install on the board"),
    "cancelled": Text("given up"),
    "damaged": Text("the version arrived damaged; the board kept the old one"),
    "went_back": Text("the new version did not work; the board went back to the old one"),
    "not_back": Text("the board did not come back after the restart; look at its screen"),
}


class BoardError(Exception):
    """The board said no. word: one of those in docs/NETWORK_EN.md."""

    def __init__(self, word, status=0, data=None):
        super().__init__(word)
        self.word, self.status, self.data = word, status, data or {}

    def __str__(self):
        return str(WHY.get(self.word, self.word))


class BoardGone(BoardError):
    """No answer: another network, the board is off, or the link broke."""

    def __init__(self, why=""):
        super().__init__("gone")
        self.why = why


def sign(key, method, path, boot, count, digest=EMPTY):
    text = "%s\n%s\n%s\n%d\n%s" % (method, path, boot, count, digest)
    return hmac.new(bytes.fromhex(key), text.encode(), hashlib.sha256).hexdigest()


def fields(**values):
    """The body of a request: name=value;name=value"""
    return ";".join("%s=%s" % x for x in values.items()).encode()


class _Counter:
    """One for the whole program: grows also between two programs, because it starts from the clock."""

    def __init__(self):
        self.lock, self.last = threading.Lock(), 0

    def next(self, above=0):
        with self.lock:
            self.last = max(int(time.time() * 1000), self.last + 1, above + 1)
            return self.last


COUNTER = _Counter()
_turn = threading.Lock()     # the requests of this program reach the board in the order of their numbers


ATTEMPTS = 10       # a number that came too late was refused before anything was done: it can be asked again


class Board:
    """address: name or number, with or without a port. Every request has its own connection."""

    def __init__(self, address, key=None, timeout=5.0):
        m = ADDRESS.match(address)
        if not m:
            raise ValueError("bad address: %r" % address)
        self.address, self.host, self.port = address, m.group(1), int(m.group(2) or 80)
        self.key, self.timeout, self.boot = key, timeout, None

    # ------------------------------------------------------------ requests

    def _send(self, method, path, body, headers, timeout, length=None):
        c = http.client.HTTPConnection(self.host, self.port, timeout=timeout or self.timeout)
        try:
            c.putrequest(method, path, skip_accept_encoding=True)
            if method != "GET":
                c.putheader("Content-Length", str(len(body) if length is None else length))
            for name, value in headers.items():
                c.putheader(name, value)
            c.endheaders()
            for piece in [body] if length is None else body:
                if piece:
                    c.send(piece)
            answer = c.getresponse()
        except (OSError, http.client.HTTPException) as e:
            early = self._early_answer(c) if length is not None else None
            if early is None:
                c.close()
                raise BoardGone(str(e) or type(e).__name__) from None
            answer = early
        answer.connection = c
        if answer.status == 200:
            return answer
        data = self._json(answer)
        raise BoardError(str(data.get("error", "http")), answer.status, data)

    @staticmethod
    def _early_answer(c):
        """The board refused before it read everything: its answer is already here."""
        try:
            return c.getresponse()
        except (OSError, http.client.HTTPException):
            return None

    @staticmethod
    def _json(answer):
        try:
            data = json.loads(answer.read(JSON_MAX))
        except (ValueError, OSError, http.client.HTTPException):
            data = {}
        finally:
            answer.close()
            answer.connection.close()
        return data if isinstance(data, dict) else {}

    def open(self, method, path, body=b"", timeout=None, digest=None, length=None):
        """A signed request; returns the open answer. body: bytes or, with length, a function that gives pieces."""
        if not self.key:
            raise BoardError("key", 401)
        if self.boot is None:
            self.hello()
        above = 0
        for attempt in range(1, ATTEMPTS + 1):
            boot = self.boot
            try:
                with _turn:
                    count = COUNTER.next(above)
                    signature = sign(self.key, method, path, boot, count, digest or hashlib.sha256(body).hexdigest())
                    headers = {"X-Dash-Count": str(count), "X-Dash-Sign": signature}
                    return self._send(method, path, body if length is None else body(), headers, timeout, length)
            except BoardError as e:
                if e.status != 401 or attempt == ATTEMPTS:
                    raise
                if e.word == "count":               # another program on this PC was faster
                    above = int(e.data.get("last", 0))
                elif self.hello()["boot"] == boot:  # not a restart: the key is not good any more
                    raise

    def ask(self, method, path, body=b"", timeout=None):
        return self._json(self.open(method, path, body, timeout))

    def send(self, path, pieces, size, digest):
        """A large body, in pieces; its SHA-256 is the one announced before."""
        return self._json(self.open("PUT", path, pieces, 60, digest, size))

    # ------------------------------------------------------- what can be asked

    def hello(self):
        """Who is there; not signed."""
        data = self._json(self._send("GET", "/v1/hello", b"", {}, None))
        if data.get("name") != NAME or not re.fullmatch(r"[0-9A-F]{8,32}", str(data.get("boot"))):
            raise BoardGone("another device")
        if data.get("api") != API:
            raise BoardError("api", 0, data)
        self.boot = data["boot"]
        return data

    def pair(self, code):
        """The code from the screen of the board -> the key; not signed."""
        data = self._json(self._send("POST", "/v1/pair", fields(code=code), {}, None))
        if not re.fullmatch(r"[0-9a-f]{64}", str(data.get("key"))):
            raise BoardGone("another device")
        self.key = data["key"]
        return self.key

    def status(self):
        return self.ask("GET", "/v1/status")

    def files(self):
        return self.ask("GET", "/v1/logs", timeout=20)["files"]

    def file(self, name, start=0):
        """The whole blocks of a file from the card, each one checked. Starts at the byte asked for."""
        answer = self.open("GET", "/v1/logs/%s?from=%d" % (name, start), timeout=20)
        try:
            yield from read_blocks(answer)
        except (OSError, http.client.HTTPException) as e:
            raise BoardGone(str(e) or type(e).__name__) from None
        finally:
            answer.close()
            answer.connection.close()

    def copied(self, name, size):
        self.ask("POST", "/v1/logs/%s/copied" % name, fields(bytes=size))

    def live(self):
        """The open answer with the records; they come until one of the two stops."""
        return self.open("GET", "/v1/live")


def _exactly(answer, size):
    data = answer.read(size)
    if len(data) != size:
        raise BoardGone("cut")
    return data


def read_blocks(answer):
    total = 0
    while True:
        size, = struct.unpack("<I", _exactly(answer, 4))
        if size == CARD_ERROR:
            raise BoardError("card")
        if size == 0:
            if struct.unpack("<I", _exactly(answer, 4))[0] != total & 0xFFFFFFFF:
                raise BoardGone("cut")
            return
        if size > BLOCK_MAX:
            raise BoardGone("bad block")
        data = _exactly(answer, size)
        if struct.unpack("<I", _exactly(answer, 4))[0] != binascii.crc32(data):
            raise BoardGone("bad block")
        total += size
        yield data


def block(data):
    """One block, as the board sends it; used by the tests."""
    return struct.pack("<I", len(data)) + data + struct.pack("<I", binascii.crc32(data))
