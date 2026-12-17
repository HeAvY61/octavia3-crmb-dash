"""From CAN frames to whole messages: ISO-TP, and the recognition of VW TP2.0.

The content of the capture is not trusted: nothing is executed and lengths are limited.
The seed and the key (27 / 67, 29 / 69) are erased here, before any output.
"""
from collections import Counter, defaultdict

from i18n import tr
from uds_names import SECRET, TP20

FRAME_GAP_US = 2000000      # the longest pause between the frames of one message


def id_text(can_id, ext):
    return "%08X" % can_id if ext else "%03X" % can_id


def two_byte_binary(data):
    """A value of exactly 2 bytes written in bits ('00000000 00001111'); otherwise empty."""
    return " ".join(format(x, "08b") for x in data) if len(data) == 2 else ""


class Message:
    __slots__ = ("seg", "t0", "t1", "id", "ext", "dir", "data", "length", "secret")

    def __init__(self, seg, t0, t1, id_, ext, dir_, data):
        self.seg, self.t0, self.t1, self.id, self.ext, self.dir = seg, t0, t1, id_, ext, dir_
        self.length = len(data)
        self.secret = data[0] in SECRET and len(data) > 2
        # After this line the secret bytes exist nowhere in the program.
        self.data = data[:2] if self.secret else data

    def hex(self, most=64):
        text = self.data[:most].hex(" ").upper()
        if self.secret:
            return text + tr(" ** ({n} bytes masked)", n=self.length - 2)
        return text + (tr(" ... ({n} bytes)", n=self.length) if self.length > most else "")

    def binary(self):
        """The bits of an answer with a single 2-byte value (41 PID, 62 DID); otherwise empty."""
        if self.secret or not self.data or self.data[0] not in (0x41, 0x62):
            return ""
        return two_byte_binary(self.data[2 if self.data[0] == 0x41 else 3:])


class IsoTp:
    """Reassembly separate for every (ID, who sent it), so two testers are not mixed."""

    def __init__(self):
        self.active = {}                      # key -> [length, data, expected SN, first t, last t]
        self.stats = Counter()
        self.flow_control = defaultdict(Counter)      # (ID, dir) -> flow control parameters
        self.padding = defaultdict(Counter)           # (ID, dir) -> the padding byte

    def abandon(self, reason, key=None):
        for k in [key] if key else list(self.active):
            if self.active.pop(k, None) is not None:
                self.stats[tr("abandoned: ") + reason] += 1

    def gap(self, missing):
        # SN has 4 bits: 15 or more missing frames may hide a whole turn.
        if missing >= 15:
            self.abandon(tr("many lost frames"))

    def _bad(self):
        self.stats[tr("invalid frame")] += 1

    def frame(self, seg, c):
        """-> a whole Message or None."""
        data = c.data
        if not data:
            return None
        kind, key, where = data[0] >> 4, (c.id, c.ext, c.dir), (id_text(c.id, c.ext), c.dir)
        if kind == 0:
            return self._single(seg, c, key, where)
        if kind == 1:
            n = (data[0] & 15) << 8 | data[1] if len(data) == 8 else 0
            if n < 8:
                return self._bad()
            self.abandon(tr("new message over an unfinished one"), key)
            self.active[key] = [n, bytearray(data[2:]), 1, c.t, c.t]
            return None
        if kind == 2:
            return self._consecutive(seg, c, key)
        if kind == 3 and len(data) >= 3:
            self.flow_control[where]["%02X %02X %02X" % tuple(data[:3])] += 1
            return None
        return self._bad()

    def _single(self, seg, c, key, where):
        data, n = c.data, c.data[0] & 15
        if not 1 <= n <= min(7, len(data) - 1):
            return self._bad()
        self.abandon(tr("new message over an unfinished one"), key)
        rest = set(data[1 + n:])
        if len(rest) == 1:
            self.padding[where]["%02X" % rest.pop()] += 1
        self.stats[tr("whole messages")] += 1
        return Message(seg, c.t, c.t, c.id, c.ext, c.dir, data[1:1 + n])

    def _consecutive(self, seg, c, key):
        a = self.active.get(key)
        if a is None:
            self.stats[tr("frame without a beginning")] += 1
        elif c.t - a[4] > FRAME_GAP_US:
            self.abandon(tr("pause too long"), key)
        elif c.data[0] & 15 != a[2] & 15:
            self.abandon(tr("lost frame"), key)
        else:
            a[1] += c.data[1:]
            a[2] += 1
            a[4] = c.t
            if len(a[1]) >= a[0]:
                del self.active[key]
                self.stats[tr("whole messages")] += 1
                return Message(seg, a[3], c.t, c.id, c.ext, c.dir, bytes(a[1][:a[0]]))
            if len(c.data) < 8:
                self.abandon(tr("short frame"), key)
        return None


class Tp20:
    """VW TP2.0: only recognised (opening on 200, A0/A1/A3/A4/A8, number of data frames)."""

    def __init__(self, event):
        self.event, self.channels, self.stats = event, {}, Counter()

    def reset(self):
        self.channels = {}

    def frame(self, seg, c):
        """True when this frame belongs to TP2.0."""
        d = c.data
        if c.ext or not d:
            return False
        if 0x200 <= c.id <= 0x2FF and len(d) == 7 and (d[1] == 0xC0 or 0xD0 <= d[1] <= 0xD8):
            self._opening(seg, c)
            return True
        op = d[0]
        if c.id in self.channels:
            self._in_channel(seg, c, op)
            return True
        # A0..A8 cannot begin an ISO-TP frame, so they are not mistaken for UDS.
        if 0x300 <= c.id <= 0x7FF and op in TP20 and (len(d) in (1, 6) or not any(d[1:])):
            what = "%02X %s" % (op, tr(TP20[op]))
            self.stats[tr("possible {what} (the channel's opening was not seen)", what=what)] += 1
            self.event(seg, c.t, "%03X" % c.id, c.dir, "TP2.0 ?", tr("{what} (channel not seen)", what=what))
            return True
        return False

    def _opening(self, seg, c):
        d = c.data
        if d[1] == 0xC0:
            text = tr("request to open a channel to module {module}", module="%02X" % d[0])
        elif d[1] == 0xD0:
            module, tester = d[2] | (d[3] & 7) << 8, d[4] | (d[5] & 7) << 8
            self.channels[module] = self.channels[tester] = "%03X/%03X" % (tester, module)
            text = tr("channel open: the tester sends on {tester}, the module on {module}",
                      tester="%03X" % tester, module="%03X" % module)
        else:
            text = tr("opening refused, code {code}", code="%02X" % d[1])
        self.stats[tr("channel openings (requests and answers)")] += 1
        self.event(seg, c.t, "%03X" % c.id, c.dir, "TP2.0", text)

    def _in_channel(self, seg, c, op):
        if op not in TP20:
            self.stats[tr("data frames / confirmations")] += 1
            return
        what = "%02X %s" % (op, tr(TP20[op]))
        self.stats[what] += 1
        if op != 0xA3:
            self.event(seg, c.t, "%03X" % c.id, c.dir, "TP2.0", what)
        if op == 0xA8:
            channel = self.channels[c.id]
            self.channels = {k: v for k, v in self.channels.items() if v != channel}
