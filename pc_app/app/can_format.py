"""The format of the CAN capture (see docs/FORMAT_EN.md): reading, writing, checksum.

Standard library only. The words written in the file (NOTE, CAPTURE, open...) are part of
the format and stay the same in every language. Up to version 3.2 some were Romanian: they are
read as the English ones.
"""
import re
from datetime import datetime, timezone

LINE_MAX = 4096           # a longer "line" is garbage and is cut
PC_PREFIX = b"#PC,"
OLD_KINDS = {"CAPTURA": "CAPTURE", "NOTA": "NOTE"}
OLD_TEXTS = {"CAPTURE": {"versiune=": "version="}, "PORT": {"deschis": "open", "pierdut:": "lost:"}, "STOP": {"octeti=": "bytes=", "cadre=": "frames="}}


def _table():
    table = []
    for i in range(256):
        c = i << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021 if c & 0x8000 else c << 1) & 0xFFFF
        table.append(c)
    return table


_CRC = _table()


def crc16(data):
    """CRC-16/CCITT-FALSE: poly 1021, init FFFF, not reflected, no final xor."""
    c = 0xFFFF
    for b in data:
        c = ((c << 8) & 0xFFFF) ^ _CRC[(c >> 8) ^ b]
    return c


def close_line(body):
    return ("$%s*%04X\n" % (body, crc16(body.encode("ascii")))).encode("ascii")


def frame_line(seq, t_us, direction, can_id, data=b"", ext=False, rtr=False, dlc=None, masked=0):
    """masked = how many bytes at the end are written XX (seed or key)."""
    if dlc is None:
        dlc = len(data)
    digits = "" if rtr else data.hex().upper()
    if masked and not rtr:
        digits = digits[:len(digits) - 2 * masked] + "XX" * masked
    return close_line("F,%X,%X,%s%s,%0*X,%X,%s" % (
        seq, t_us, direction, "r" if rtr else "", 8 if ext else 3, can_id, dlc, digits))


def marker_line(seq, t_us, name, **fields):
    return close_line("M,%X,%X,%s,%s" % (
        seq, t_us, name, ";".join("%s=%s" % p for p in fields.items())))


class Frame:
    """dir: R = received by the board, T = sent by it; t in microseconds of the board's clock."""
    __slots__ = ("seq", "t", "dir", "id", "ext", "rtr", "dlc", "data", "masked")

    def __init__(self, seq, t, dir_, id_, ext, rtr, dlc, data, masked):
        self.seq, self.t, self.dir, self.id, self.ext = seq, t, dir_, id_, ext
        self.rtr, self.dlc, self.data, self.masked = rtr, dlc, data, masked


class Marker:
    __slots__ = ("seq", "t", "name", "fields")

    def __init__(self, seq, t, name, fields):
        self.seq, self.t, self.name, self.fields = seq, t, name, fields


CAR_KEYS = ("car", "car_name", "vin", "engine_code", "gearbox")     # what car_page() gives


def _car_word(fields, key):
    return fields.get(key, "").replace("_", " ").strip()


def _car_gearbox(fields):
    """The name of the automatic gearbox from the board's sheet of the engine, else "manual" or "automatic"."""
    kind = _car_word(fields, "gearbox")
    return _car_word(fields, "gearbox_name") or (kind if kind in ("manual", "automatic") else "")


def car_text(fields):
    """The CAR marker of the board (V13.9) as one line: "Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual".
    Without the VIN: this line also goes into reports and into the console."""
    def word(key):
        return _car_word(fields, key)
    parts = (" ".join(filter(None, (word("make"), word("model")))), word("year"),
             " ".join(filter(None, (word("engine_name"), word("engine")))), _car_gearbox(fields) if word("engine") else "")
    return ", ".join(p for p in parts if p)


def car_page(fields):
    """The CAR marker for the local page (PC 3.7), each thing under its own name, the VIN too; only what is known.
    The engine code is the one the engine computer told, or the one the board deduced; the gearbox is a name, not a code read."""
    def word(key):
        return _car_word(fields, key)
    name = ", ".join(filter(None, (" ".join(filter(None, (word("make"), word("model")))), word("year"))))
    engine = word("engine") + (" (%s)" % word("engine_name") if word("engine") and word("engine_name") else "")
    values = (car_text(fields), name, word("vin"), engine, _car_gearbox(fields))
    return {key: value for key, value in zip(CAR_KEYS, values) if value}


def repeated(x):
    """How many frames, identical to the one before, a REPEAT marker stands for; 0 for everything else."""
    if not isinstance(x, Marker) or x.name != "REPEAT":
        return 0
    n, first = x.fields.get("n", ""), x.fields.get("from", "")
    return int(n) if n.isdigit() and first.isdigit() and int(n) == x.seq - int(first) + 1 else 0


def first_seq(x):
    """The first sequence number a record covers: what is missing before it was really lost."""
    return x.seq - max(0, repeated(x) - 1)


class PcLine:
    """A line added by the PC; time in seconds of its clock."""
    __slots__ = ("time", "kind", "text")

    def __init__(self, time, kind, text):
        self.time, self.kind, self.text = time, kind, text


_RE_F = re.compile(rb"F,([0-9A-F]{1,8}),([0-9A-F]{1,16}),([RT])(r?),([0-9A-F]{3}|[0-9A-F]{8}),([0-8]),((?:[0-9A-F]{2}|XX){0,8})\Z")
_RE_M = re.compile(rb"M,([0-9A-F]{1,8}),([0-9A-F]{1,16}),([A-Z_]{1,16}),([A-Za-z0-9_.:+\-=;]{0,180})\Z")
_RE_PC = re.compile(r"#PC,(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{3}),([A-Z_]{1,20}),(.*)\Z", re.S)


def to_seconds(text):
    """Local time, without a zone, as seconds. None when it is not a valid date."""
    try:
        return datetime.fromisoformat(text).replace(tzinfo=timezone.utc).timestamp()
    except (ValueError, OverflowError):
        return None


def to_time(seconds, milliseconds=True):
    """The other way round: 2026-12-16T12:34:56.789."""
    try:
        d = datetime.fromtimestamp(seconds, timezone.utc)
    except (ValueError, OverflowError, OSError):
        return "?"
    return d.strftime("%Y-%m-%dT%H:%M:%S") + (".%03d" % (d.microsecond // 1000) if milliseconds else "")


def _pc_words(kind, text):
    """The English words of a line written by the PC; a note is left as it was typed."""
    kind = OLD_KINDS.get(kind, kind)
    for old, new in OLD_TEXTS.get(kind, {}).items():
        if text.startswith(old) or ";" + old in text:
            text = text.replace(old, new, 1)
    return kind, text


def pc_line(time_s, kind, text=""):
    clean = "".join(c if c.isprintable() else " " for c in text)[:300]
    return ("#PC,%s,%s,%s\n" % (to_time(time_s), kind, clean)).encode("utf-8", "replace")


def _body(body):
    """The body of a $...* line, with its checksum already verified -> object or None."""
    m = _RE_F.match(body)
    if m:
        seq, t, d, r, id_text, dlc, digits = m.groups()
        dlc, rtr = int(dlc), bool(r)
        ext, can_id = len(id_text) == 8, int(id_text, 16)
        if len(digits) != (0 if rtr else 2 * dlc) or can_id > (0x1FFFFFFF if ext else 0x7FF):
            return None
        masked = b"X" in digits
        return Frame(int(seq, 16), int(t, 16), d.decode(), can_id, ext, rtr, dlc,
                     bytes.fromhex(digits.replace(b"X", b"0").decode()), masked)
    m = _RE_M.match(body)
    if m:
        seq, t, name, rest = m.groups()
        fields = {}
        for p in rest.decode().split(";"):
            k, equal, v = p.partition("=")
            if equal:
                fields[k] = v
        return Marker(int(seq, 16), int(t, 16), name.decode(), fields)
    return None


def parse_line(raw):
    """bytes -> (kind, object). Kinds:
    'F' frame, 'M' marker, 'PC' line written by the PC, 'TXT' plain text,
    'BAD' capture line with a wrong checksum or cut, 'EMPTY'.
    Text stuck before a $ does not spoil the line: every '$' is tried.
    """
    raw = raw.rstrip(b"\r\n")
    if not raw:
        return "EMPTY", None
    if raw.startswith(PC_PREFIX):
        m = _RE_PC.match(raw.decode("utf-8", "replace"))
        s = to_seconds(m.group(1)) if m else None
        return ("PC", PcLine(s, *_pc_words(m.group(2), m.group(3)))) if s is not None else ("BAD", None)
    suspect = False
    at = raw.find(b"$")
    while at >= 0:
        rest = raw[at + 1:]
        if rest[:2] in (b"F,", b"M,"):
            suspect = True
            star = rest.find(b"*")
            if star > 0 and re.fullmatch(rb"[0-9A-F]{4}", rest[star + 1:]):
                if crc16(rest[:star]) == int(rest[star + 1:], 16):
                    found = _body(rest[:star])
                    if found is not None:
                        return ("F" if isinstance(found, Frame) else "M"), found
        at = raw.find(b"$", at + 1)
    # The beginning of a capture line was lost: it ends in *hhhh.
    if suspect or re.search(rb",[0-9A-FX]*\*[0-9A-F]{4}\Z", raw):
        return "BAD", None
    return "TXT", None


def read_lines(file):
    """Lines of a binary file, of limited length."""
    while True:
        line = file.readline(LINE_MAX)
        if not line:
            return
        yield line
