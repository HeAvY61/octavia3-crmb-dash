"""From messages to questions and answers: UDS and OBD pairs, sessions, refusals, values."""
from collections import Counter, defaultdict

from i18n import tr
from isotp import id_text
from uds_names import (CAN_BE_SILENT, PID_LENGTH, WITH_SUBFUNCTION, refusal_text, service_text, session_name, unsigned)

SESSION_US = 5000000        # the ECU leaves the session after about 5 s without requests
EXPIRES_US = 5000000        # how long an answer is awaited
READS = (0x22, 0x01, 0x02, 0x09)


def is_diagnostic(can_id, ext):
    if ext:
        return can_id >> 16 in (0x17FC, 0x17FE, 0x18DA, 0x18DB)
    return 0x700 <= can_id <= 0x7FF


def is_functional(can_id, ext):
    return can_id >> 16 == 0x18DB if ext else can_id in (0x7DF, 0x700)


def answer_id(can_id, ext):
    """The ID on which the ECU asked on can_id answers (710 -> 77A, 7E0 -> 7E8)."""
    if ext:
        if can_id >> 16 == 0x17FC:
            return can_id + 0x20000
        return (can_id & 0xFFFF0000) | ((can_id & 0xFF) << 8) | (can_id >> 8 & 0xFF)
    return can_id + 8 if 0x7E0 <= can_id <= 0x7E7 else can_id + 0x6A


def is_request(m):
    if not m.ext:
        if 0x7E0 <= m.id <= 0x7E7 or is_functional(m.id, False):
            return True
        if 0x7E8 <= m.id <= 0x7EF:
            return False
    elif m.id >> 16 in (0x17FC, 0x18DB):
        return True
    elif m.id >> 16 == 0x17FE:
        return False
    return not m.data[0] & 0x40


def split_answer(body, ids, width, lengths, steps=4000):
    """The ways in which body = id1 data1 id2 data2 ...; at most two (2 = ambiguous)."""
    found, left = [], [steps]

    def search(i, p, acc):
        left[0] -= 1
        if left[0] < 0 or len(found) > 1:
            return
        if i == len(ids):
            if p == len(body):
                found.append(list(acc))
            return
        if body[p:p + width] != ids[i].to_bytes(width, "big"):
            return
        start = p + width
        known = lengths(ids[i])
        if known:
            ends = [start + n for n in sorted(known)]
        elif i == len(ids) - 1:
            ends = [len(body)]
        else:
            following = ids[i + 1].to_bytes(width, "big")
            ends, q = [], body.find(following, start + 1)
            while q >= 0:
                ends.append(q)
                q = body.find(following, q + 1)
        for end in ends:
            if start < end <= len(body):
                acc.append((ids[i], body[start:end]))
                search(i + 1, end, acc)
                acc.pop()

    if len(ids) <= 64:
        search(0, 0, [])
    if left[0] < 0 and len(found) == 1:
        return found * 2            # search not finished: it is not known to be the only way
    return found


class Stat:
    """A service + DID that one source asks one ECU for."""

    def __init__(self):
        self.requests = self.ok = self.unanswered = self.pending = self.omitted = 0
        self.refusals = Counter()
        self.latency = []             # ms
        self.times = []               # (seg, t) of the requests
        self.sessions_ok, self.sessions_refused = Counter(), Counter()


class Request:
    __slots__ = ("m", "sid", "keys", "ecu", "functional", "silent", "uncertain", "answers", "limit", "stats", "service")


class Series:
    def __init__(self):
        self.points = []              # (seg, t, bytes, session, source, sure)


class Uds:
    def __init__(self):
        self.waiting = []
        self.stat = defaultdict(Stat)         # (source, ecu, sid, key)
        self.service = defaultdict(Stat)      # (source, ecu, sid, ""): a message counts once
        self.series = defaultdict(Series)     # (ecu, key)
        self.session = {}                     # ecu -> text
        self.last_request = {}                # ecu -> t
        self.dynamic = {}                     # (ecu, did) -> [version, [(name, bytes)]]
        self.versions = Counter()
        self.lengths = defaultdict(set)       # (ecu, did) -> lengths seen in simple reads
        self.postponed = []
        self.events = []                      # (seg, t, ecu, source, kind, text, sid)
        self.stats = Counter()
        self.seen_3e = set()

    def event(self, seg, t, ecu, source, kind, text, sid=None):
        self.events.append((seg, t, ecu, source, kind, text, sid))

    def _session(self, ecu):
        return self.session.get(ecu, "?")

    def _expire(self, seg, t, ecu):
        if self._session(ecu) not in ("?", "01") and t - self.last_request.get(ecu, t) > SESSION_US:
            self.event(seg, self.last_request[ecu] + SESSION_US, ecu, "", "SESSION",
                       tr("probably back to 01 (over 5 s without requests)"))
            self.session[ecu] = "01"

    def new_segment(self):
        self.gap()
        self.waiting = []
        self.session, self.last_request, self.dynamic = {}, {}, {}

    def gap(self):
        """Frames were lost: the open requests give neither latency nor "no answer"."""
        for c in self.waiting:
            c.uncertain = True

    @staticmethod
    def _close(c):
        if not c.answers and not c.silent and not c.uncertain:
            for s in (c.service, *c.stats):
                s.unanswered += 1

    def message(self, m):
        still = []
        for c in self.waiting:
            if m.t0 > c.limit:
                self._close(c)
            else:
                still.append(c)
        self.waiting = still
        if is_request(m):
            self._request(m)
        else:
            self._answer(m)

    # ------------------------------------------------------------- requests

    @staticmethod
    def keys(m):
        d, sid = m.data, m.data[0]
        if sid in (0x22, 0x24, 0x2E, 0x2F):
            body = d[1:] if sid in (0x22, 0x24) else d[1:3]
            return [unsigned(body[i:i + 2]) for i in range(0, len(body) - 1, 2)]
        if sid in (0x01, 0x09):
            return list(d[1:])
        if sid == 0x02:
            return list(d[1:2])
        if sid == 0x31:
            return [(d[1] & 0x7F) << 16 | unsigned(d[2:4])] if len(d) >= 4 else []
        if sid == 0x2C:
            return [unsigned(d[2:4])] if len(d) >= 4 else []
        if sid in WITH_SUBFUNCTION and len(d) > 1:
            return [d[1] & 0x7F]
        return []

    @staticmethod
    def key_text(sid, key):
        if key is None:
            return ""
        if sid in (0x22, 0x2E, 0x2F, 0x24, 0x2C):
            return "%04X" % key
        if sid == 0x31:
            return "%02X %04X" % (key >> 16, key & 0xFFFF)
        return "%02X" % key

    def _request(self, m):
        c = Request()
        c.m, c.sid, c.functional = m, m.data[0], is_functional(m.id, m.ext)
        c.ecu = id_text(m.id, m.ext) if c.functional else id_text(answer_id(m.id, m.ext), m.ext)
        c.keys, c.uncertain, c.answers = self.keys(m), False, set()
        c.silent = c.sid in CAN_BE_SILENT and len(m.data) > 1 and bool(m.data[1] & 0x80)
        c.limit = m.t1 + EXPIRES_US
        for ecu in list(self.session) if c.functional else [c.ecu]:
            self._expire(m.seg, m.t0, ecu)
            self.last_request[ecu] = m.t1
        if not c.silent:
            self._drop_older(m)
        c.stats = []
        for key in (c.keys or [None]):
            s = self.stat[(m.dir, c.ecu, c.sid, self.key_text(c.sid, key))]
            s.requests += 1
            s.times.append((m.seg, m.t0))
            c.stats.append(s)
        c.service = self.service[(m.dir, c.ecu, c.sid, "")]
        c.service.requests += 1
        c.service.times.append((m.seg, m.t0))
        self.waiting.append(c)
        if c.sid == 0x3E:
            if (m.seg, m.dir, c.ecu) not in self.seen_3e:
                self.seen_3e.add((m.seg, m.dir, c.ecu))
                self.event(m.seg, m.t0, c.ecu, m.dir, "TESTER PRESENT", tr("first time: ") + m.hex(), c.sid)
        elif c.sid not in READS:
            self.event(m.seg, m.t0, c.ecu, m.dir, "REQUEST", "%s: %s" % (service_text(c.sid), m.hex(32)), c.sid)

    def _drop_older(self, m):
        """Same tester, same ID, new request: the old one will not be answered any more."""
        still = []
        for c in self.waiting:
            if (c.m.id, c.m.ext, c.m.dir) == (m.id, m.ext, m.dir) and not c.silent:
                self._close(c)
            else:
                still.append(c)
        self.waiting = still

    # -------------------------------------------------------------- answers

    @staticmethod
    def _matches(c, ecu, sid, d, negative):
        if c.sid != sid or not (c.functional or c.ecu == ecu) or ecu in c.answers:
            return False
        if negative or not c.keys:
            return True
        if sid in (0x22, 0x24, 0x2E, 0x2F):
            return len(d) >= 3 and unsigned(d[1:3]) in c.keys
        if sid == 0x2C:
            return len(d) < 4 or unsigned(d[2:4]) in c.keys
        if sid == 0x31:
            return len(d) >= 4 and ((d[1] & 0x7F) << 16 | unsigned(d[2:4])) in c.keys
        return len(d) >= 2 and (d[1] if sid in (1, 2, 9) else d[1] & 0x7F) in c.keys

    def _answer(self, m):
        d, ecu = m.data, id_text(m.id, m.ext)
        negative = d[0] == 0x7F
        if negative and len(d) < 3 or d[0] < 0x40:
            self.stats[tr("invalid answer")] += 1
            return
        sid = d[1] if negative else d[0] - 0x40
        self._expire(m.seg, m.t0, ecu)
        candidates = [c for c in self.waiting if self._matches(c, ecu, sid, d, negative)]
        c = candidates[0] if candidates else None
        if len(candidates) > 1:
            self.stats[tr("answer matching several requests (the oldest was taken)")] += 1
        if c is None:
            self.stats[tr("answer without a request seen")] += 1
        if negative and d[2] == 0x78:
            if c is not None:
                c.limit = m.t1 + EXPIRES_US
                for s in (c.service, *c.stats):
                    s.pending += 1
            return
        source, session = c.m.dir if c else "", self._session(ecu)
        if c is not None:
            self._count(c, m, ecu, sid, session, negative)
        if negative:
            if sid not in READS:
                self.event(m.seg, m.t0, ecu, source, "REFUSAL", "%s: %s" % (service_text(sid), refusal_text(d[2])), sid)
        elif sid in (0x22, 0x01, 0x09):
            if c is not None:
                self._values(m, c, ecu, sid, session)
        elif sid == 0x10 and len(d) >= 2:
            new = "%02X" % (d[1] & 0x7F)
            self.session[ecu], self.last_request[ecu] = new, m.t1
            self.event(m.seg, m.t0, ecu, source, "SESSION",
                       tr("{session} open: {data}", session=session_name(new), data=m.hex()), sid)
        elif sid not in (0x3E, 0x02):
            if sid == 0x11:
                self.session[ecu] = "01"
            self.event(m.seg, m.t0, ecu, source, "ANSWER", "%s: %s" % (service_text(sid), m.hex(32)), sid)
            if sid == 0x2C and c is not None:
                self._define_dynamic(c.m, ecu)

    def _count(self, c, m, ecu, sid, session, negative):
        first = not c.answers
        c.answers.add(ecu)
        for s in (c.service, *c.stats):
            if first and not c.uncertain:
                s.latency.append((m.t0 - c.m.t1) / 1000)
            if negative:
                s.refusals[m.data[2]] += 1
                s.sessions_refused[session] += 1
            elif s is c.service or sid not in (0x22, 0x01, 0x09):
                s.ok += 1
                s.sessions_ok[session] += 1
        if not c.functional:
            self.waiting.remove(c)

    def _define_dynamic(self, m, ecu):
        d = m.data
        kind = d[1] & 0x7F
        if kind == 3:
            for k in [k for k in self.dynamic if k[0] == ecu and (len(d) < 4 or k[1] == unsigned(d[2:4]))]:
                del self.dynamic[k]
            return
        if len(d) < 5:
            return
        did, parts = unsigned(d[2:4]), []
        if kind == 1:
            for i in range(4, len(d) - 3, 4):
                parts.append((tr("{did}[pos {at}, {n} bytes]", did="%04X" % unsigned(d[i:i + 2]), at=d[i + 2], n=d[i + 3]), d[i + 3]))
        elif kind == 2:
            address, size = d[4] & 15, d[4] >> 4
            if address and size:
                for i in range(5, len(d) - address - size + 1, address + size):
                    n = unsigned(d[i + address:i + address + size])
                    parts.append((tr("mem {at}[{n} bytes]", at=d[i:i + address].hex().upper(), n=n), n))
        if not parts:
            return
        # A new definition without erasing is added to the old one; the series gets another number.
        old = self.dynamic.get((ecu, did), (0, []))[1]
        self.versions[(ecu, did)] += 1
        self.dynamic[(ecu, did)] = [self.versions[(ecu, did)], old + parts]
        self.event(m.seg, m.t0, ecu, m.dir, "DYNAMIC DID", "%04X#%d = %s" % (
            did, self.versions[(ecu, did)], " + ".join(p[0] for p in old + parts)), 0x2C)

    # --------------------------------------------------------------- values

    def _values(self, m, c, ecu, sid, session):
        body = m.data[1:]
        dynamic = {k: self.dynamic[(ecu, k)] for k in c.keys if sid == 0x22 and (ecu, k) in self.dynamic}
        about = (m.seg, m.t0, ecu, sid, session, c.m.dir, c.stats, dynamic)
        if len(c.keys) == 1:
            width = 2 if sid == 0x22 else 1
            if sid == 0x22 and not dynamic:
                self.lengths[(ecu, c.keys[0])].add(len(body) - 2)
            self._add(about, c.keys, [(c.keys[0], body[width:])], True)
        elif c.keys and not self._try_split(about, c.keys, body, False):
            self.postponed.append((about, list(c.keys), body))

    def _try_split(self, about, keys, body, final):
        ecu, sid, dynamic = about[2], about[3], about[7]
        width = 2 if sid == 0x22 else 1

        def known(k):
            if sid == 0x01:
                return {PID_LENGTH[k]} if k in PID_LENGTH else None
            if sid == 0x22:
                if k in dynamic:
                    return {sum(p[1] for p in dynamic[k][1])}
                return self.lengths.get((ecu, k))
            return None

        ways, sure = split_answer(body, keys, width, known), all(known(k) for k in keys)
        if not ways and final:
            # The ECU may leave out what it does not support.
            present = [k for k in keys if k.to_bytes(width, "big") in body]
            if len(present) < len(keys):
                ways, sure = split_answer(body, present, width, known), False
            if not ways:
                ways, sure = split_answer(body, keys, width, lambda k: None), False
        if len(ways) != 1 or not (sure or final):
            return False
        self._add(about, keys, ways[0], sure)
        return True

    def _add(self, about, keys, pairs, sure):
        seg, t, ecu, sid, session, source, stats, dynamic = about
        received = {k for k, _ in pairs}
        for k, s in zip(keys, stats):
            if k in received:
                s.ok += 1
                s.sessions_ok[session] += 1
            else:
                s.omitted += 1
        for k, data in pairs:
            if not data:
                continue
            name = self.key_text(sid, k) if sid == 0x22 else "%02X:%02X" % (sid, k)
            if k in dynamic:
                version, parts = dynamic[k]
                name += "#%d" % version
                if len(data) == sum(p[1] for p in parts):
                    i = 0
                    for part, n in parts:
                        self.series[(ecu, part)].points.append((seg, t, data[i:i + n], session, source, sure))
                        i += n
            self.series[(ecu, name)].points.append((seg, t, data, session, source, sure))

    def finish(self):
        self.gap()
        self.waiting = []
        for about, keys, body in self.postponed:
            if not self._try_split(about, keys, body, True):
                self.stats[tr("answer with several DIDs, unsure split (values ignored)")] += 1
                for s in about[6]:
                    s.ok += 1
                    s.sessions_ok[about[4]] += 1
        self.postponed = []
        for s in self.series.values():
            s.points.sort(key=lambda p: p[:2])
        self.events.sort(key=lambda e: e[:2])
