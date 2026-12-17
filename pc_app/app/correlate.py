"""Looks for the DID, the byte and the scale that hold a known value.

Input: notes such as "angle 12.1" or "gear 2", and the series of values.
The result is a list of candidates, not a proof.
"""
import re
from bisect import bisect_left
from collections import Counter, defaultdict

from i18n import tr

_RE = re.compile(r"\s*([^\d+\-]*?)\s*([-+]?\d{1,9}(?:[.,]\d{1,6})?)(?!\d)")

SCALES = sorted({1, 2, 5, 10, 0.5, 0.25, 0.2, 0.75, 0.1, 0.05, 0.04, 0.02, 0.01, 0.005, 0.001, 1 / 8, 1 / 16, 1 / 32, 1 / 64,
                 1 / 128, 1 / 256, 100 / 255, 100 / 256, 0.0078125, 0.0234375, 0.005859375})
OFFSETS = (0, -40, -50, -100, -128, -273.1, -273.15, -327.68, -3276.8, -64, -1, 1)

ROUND, FITTED, TABLE = "round", "fitted", "table"       # kinds of formula


def label_value(text):
    """'angle 12.1 degrees' -> ('angle', 12.1, precision 0.1) or None."""
    m = _RE.match(text)
    if not m or not m.group(1).strip():
        return None
    v = m.group(2).replace(",", ".")
    decimals = len(v.partition(".")[2])
    return m.group(1).strip().lower()[:60], float(v), 10.0 ** -decimals


def group_notes(notes):
    """notes: [(time, text)] -> label -> [(time, value, precision)]"""
    r = defaultdict(list)
    for t, text in notes:
        found = label_value(text)
        if found:
            r[found[0]].append((t, found[1], found[2]))
    return r


class Reading:
    """One way of reading a value: from which byte, how many bytes, signed or not."""

    def __init__(self, name, first, width, read, signed=False, last=False):
        self.name, self.first, self.width, self.read, self.signed = name, first, width, read, signed
        self.sign_byte = first + width - 1 if last else first


def _readings(length):
    """All the ways of reading a value from `length` bytes."""
    for i in range(length):
        yield Reading(tr("byte {n}", n=i + 1), i, 1, lambda d, i=i: d[i])
        yield Reading(tr("byte {n} signed", n=i + 1), i, 1, lambda d, i=i: d[i] - 256 * (d[i] > 127), signed=True)
        yield Reading(tr("byte {n}, upper 4 bits", n=i + 1), i, 1, lambda d, i=i: d[i] >> 4)
        yield Reading(tr("byte {n}, lower 4 bits", n=i + 1), i, 1, lambda d, i=i: d[i] & 15)
        for n in (2, 3, 4):
            if i + n > length:
                continue
            for order in ("big", "little"):
                if n == 3 and order == "little":
                    continue
                where = tr("bytes {a}-{b}" if order == "big" else "bytes {a}-{b} reversed", a=i + 1, b=i + n)
                for signed in (False, True):
                    yield Reading(tr("{where} signed", where=where) if signed else where, i, n,
                                  lambda d, i=i, n=n, o=order, s=signed: int.from_bytes(d[i:i + n], o, signed=s),
                                  signed=signed, last=order == "little")


def _median(v):
    v = sorted(v)
    return v[len(v) // 2]


def _line(x, y):
    n = len(x)
    mx, my = sum(x) / n, sum(y) / n
    sxx = sum((a - mx) ** 2 for a in x)
    if sxx == 0:
        return None
    a = sum((p - mx) * (q - my) for p, q in zip(x, y)) / sxx
    return a, my - a * mx


def _errors(x, y, a, b):
    e = [abs(a * p + b - q) for p, q in zip(x, y)]
    return (sum(v * v for v in e) / len(e)) ** 0.5, max(e)


def _linear(x, y, span, tolerance):
    """(score, scale, offset, largest error, kind, "") or None."""
    line = _line(x, y)
    if not line or not line[0]:
        return None
    a, b = line
    rms, largest = _errors(x, y, a, b)
    if rms / span > 0.10:
        return None
    best = (rms / span + 0.02, a, b, largest, FITTED, "")
    for s in SCALES:
        if abs(abs(a) - s) > 0.15 * s:
            continue
        scale = s if a > 0 else -s
        for offset in OFFSETS:
            rms2, largest2 = _errors(x, y, scale, offset)
            score = rms2 / span + (0 if offset == 0 else 0.004)
            if largest2 <= tolerance and score < best[0]:
                best = (score, scale, offset, largest2, ROUND, "")
    return best


def _codes(x, y, repeated):
    """A code without a linear link (gears): the same number always has the same code."""
    code = defaultdict(set)
    for v, xv in zip(y, x):
        code[v].add(xv)
    codes = [next(iter(s)) for s in code.values()]
    if (all(len(s) == 1 for s in code.values()) and len(set(codes)) == len(codes)
            and sum(1 for n in repeated.values() if n > 1) >= 2):
        return (0.08, None, None, 0, TABLE, ", ".join("%g=%02X" % (v, next(iter(code[v])) & 0xFF) for v in sorted(code)))
    return None


def _windows(series, points, window):
    """[(value, [bytes])]: what was read around each note."""
    times, found = [p[0] for p in series], []
    for t, v, _ in points:
        i, j = bisect_left(times, t - window), bisect_left(times, t + window)
        if j - i > 41:              # the nearest to the key press
            c = bisect_left(times, t)
            i, j = max(i, c - 20), min(j, c + 21)
        if j > i:
            found.append((v, [p[1] for p in series[i:j]]))
    return found


def correlate(series, points, window=1.0, most=40):
    """series: {(ecu, key): [(time, bytes)]} sorted; points: [(time, value, precision)].

    -> (list of candidates, text). Every candidate is a dict.
    """
    values = [p[1] for p in points]
    distinct = len(set(values))
    if distinct < 3:
        return [], tr("there are {n} different values; at least 3 are needed (6 recommended, both rising and falling)", n=distinct)
    span = max(values) - min(values)
    tolerance = max(0.02 * span, 0.5 * max(p[2] for p in points))
    repeated = Counter(values)
    found, tried = [], 0
    for (ecu, key), s in series.items():
        windows = _windows(s, points, window)
        y = [v for v, _ in windows]
        if len(set(y)) < 3:
            continue
        length = min(min(len(d) for d in f) for _, f in windows)
        everything = [d for _, f in windows for d in f]
        fixed = [len({d[i] for d in everything}) == 1 for i in range(length)]
        negative = [any(d[i] > 127 for d in everything) for i in range(length)]
        missing = 1 - len(windows) / len(points)
        for r in _readings(min(length, 128)):
            if all(fixed[r.first:r.first + r.width]):
                continue
            if r.width > 1 and (fixed[r.first] or fixed[r.first + r.width - 1]):
                continue            # the same information as the shorter reading
            if r.signed and not negative[r.sign_byte]:
                continue            # the sign changes nothing
            x = [_median([r.read(d) for d in f]) for _, f in windows]
            tried += 1
            if len(set(x)) < 3:
                continue
            best = _linear(x, y, span, tolerance)
            if best is None and r.width == 1:
                best = _codes(x, y, repeated)
            if best is None:
                continue
            found.append({
                "ecu": ecu, "key": key, "where": r.name, "score": best[0] + 0.1 * missing + 0.001 * r.width,
                "scale": best[1], "offset": best[2], "error": best[3], "kind": best[4], "table": best[5],
                "points": len(windows), "of": len(points),
            })
    found.sort(key=lambda c: c["score"])
    return found[:most], _verdict(points, distinct, tried, len(found))


def _verdict(points, distinct, tried, found):
    trust = (tr("weak (only {n} different values)", n=distinct) if distinct < 5 else
             tr("medium") if distinct < 8 else tr("good"))
    text = tr("{points} points, {distinct} different values, {tried} possible readings tried; confidence: {trust}",
              points=len(points), distinct=distinct, tried=tried, trust=trust)
    if found > 5:
        text += tr(". Many candidates: more measurements are needed to be left with one")
    ordered = [p[1] for p in sorted(points)]
    if ordered in (sorted(ordered), sorted(ordered, reverse=True)):
        text += tr(". WARNING: the values go in one direction only; any counter or temperature that rises seems to match")
    return text
