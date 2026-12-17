"""What the report and the comparison have in common: numbers, CSV files, rows of statistics."""
import csv
import os
from collections import Counter, defaultdict

import i18n
import live
import uds_names
from capture_file import read_capture
from can_format import to_seconds, to_time
from correlate import FITTED, TABLE
from i18n import tr

# ------------------------------------------------------------------- numbers


def short_number(x, decimals=2):
    """Without zeros at the end; decimal comma in Romanian, as in the board's logs."""
    if x is None:
        return ""
    if isinstance(x, int):
        return str(x)
    text = "%.*f" % (decimals, x)
    if decimals:
        text = text.rstrip("0").rstrip(".")
    return text.replace(".", ",") if i18n.language() == "ro" else text


def excel_cell(x):
    """A text that is safe for Excel: nothing from the capture becomes a formula."""
    if x is None:
        return ""
    if isinstance(x, (int, float)):
        return short_number(x, 4)
    x = "".join(c if c.isprintable() else " " for c in str(x))
    return "'" + x if x[:1] in ("=", "+", "-", "@") else x


class Csv:
    """A CSV as Excel opens it with a double-click: ; and decimal comma in Romanian, , and point in English."""

    def __init__(self, folder, name, header):
        self.f = open(os.path.join(folder, name), "w", encoding="utf-8-sig", newline="")
        self.w = csv.writer(self.f, delimiter=";" if i18n.language() == "ro" else ",")
        self.w.writerow(header)

    def row(self, *cells):
        self.w.writerow([excel_cell(x) for x in cells])

    def __enter__(self):
        return self

    def __exit__(self, *a):
        self.f.close()


def write_csv(folder, name, header, rows):
    with Csv(folder, name, header) as c:
        for row in rows:
            c.row(*row)


def output_folder(capture, output, suffix):
    folder = output or os.path.splitext(os.path.abspath(capture))[0] + suffix
    os.makedirs(folder, exist_ok=True)
    return folder


# ---------------------------------------------------------------- statistics

def percentile(v, p):
    return v[min(len(v) - 1, int(p * len(v)))] if v else None


def latency(s):
    """(minimum, median, 95 %, maximum), ms"""
    v = sorted(s.latency)
    return (v[0], percentile(v, .5), percentile(v, .95), v[-1]) if v else (None,) * 4


def typical_interval(s):
    """Between requests, in ms."""
    v = sorted((b[1] - a[1]) / 1000 for a, b in zip(s.times, s.times[1:]) if a[0] == b[0])
    return percentile(v, .5)


def sessions_text(c):
    return ", ".join("%s (%d)" % (uds_names.session_name(k), n) for k, n in sorted(c.items()))


def refusals_text(c):
    return ", ".join("%s (%d)" % (uds_names.refusal_text(k), n) for k, n in c.most_common())


def service_label(sid):
    return "%02X %s" % (sid, uds_names.service_name(sid))


def stat_header():
    return (tr("Who asks"), "ECU", tr("Service"), "DID / PID", tr("Requests"), tr("Answers"), tr("Refusals"), tr("No answer"),
            tr("Per second"), tr("Typical interval ms"), tr("Minimum latency"), tr("Median latency"), tr("Latency 95%"),
            tr("Maximum latency"), tr("Refusal codes"), tr("Sessions with an answer"))


def stat_row(k, s):
    source, ecu, sid, key = k
    i = typical_interval(s)
    return (uds_names.source_name(source), ecu, service_label(sid), key, s.requests, s.ok, sum(s.refusals.values()), s.unanswered,
            1000 / i if i else None, i, *latency(s), refusals_text(s.refusals), sessions_text(s.sessions_ok))


def session_bound_dids(r):
    """DIDs answered only in some sessions, and how sure the conclusion is."""
    seen = defaultdict(lambda: [Counter(), Counter()])
    for (_, ecu, sid, key), s in r.uds.stat.items():
        if sid == 0x22:
            seen[(ecu, key)][0].update(s.sessions_ok)
            seen[(ecu, key)][1].update(s.sessions_refused)
    used = defaultdict(set)
    for (ecu, _), (ok, refused) in seen.items():
        used[ecu] |= set(ok) | set(refused)
    out = []
    for (ecu, key), (ok, refused) in sorted(seen.items()):
        if not ok or len(used[ecu]) < 2:
            continue
        only_refused = set(refused) - set(ok)
        if only_refused:
            out.append((ecu, key, sessions_text(ok), sessions_text(Counter({k: refused[k] for k in only_refused})),
                        tr("yes: refused in the other session")))
        elif len(ok) == 1 and "?" not in ok:
            out.append((ecu, key, sessions_text(ok), "", tr("unknown: it was not asked for in another session")))
    return out


# --------------------------------------------------------- health and protocol

def health(r):
    """[(text, is it a problem)]"""
    k = r.kinds
    out = [(tr("{frames} CAN frames, {messages} diagnostic messages, {text} lines of plain text",
               frames=k["F"], messages=r.messages, text=k["TXT"]), False)]
    if not k["F"]:
        out.append((tr("The file has no CAN frames in the V12.4 format."), True))
    if k["BAD"]:
        out.append((tr("{n} bad lines (wrong checksum or cut line), ignored", n=k["BAD"]), True))
    if r.lost:
        out.append((tr("{n} records missing by their sequence number, in {places} places", n=r.lost,
                       places=sum(s.gaps for s in r.segments)), True))
    if r.duplicates:
        out.append((tr("{n} repeated records, counted once", n=r.duplicates), False))
    if not r.lost and not k["BAD"] and k["F"]:
        out.append((tr("No loss seen in the file."), False))
    said = (("twai_lost", tr("frames lost while receiving on the board")), ("usb_drop", tr("records dropped on the way to USB")),
            ("sd_drop", tr("records dropped on the way to the card")), ("bus_err", tr("errors on the bus")))
    for i, s in enumerate(r.segments):
        for field, what in said:
            v = s.stat.get(field, "")
            if v.isdigit() and int(v):
                out.append((tr("Start {i}: the board reports {n} {what}", i=i + 1, n=v, what=what), True))
    if not r.absolute and r.segments:
        out.append((tr("No real time (neither the PC's nor a valid clock on the board): times are seconds from the beginning."), True))
    return out


def protocol_summary(r):
    rows = [("ISO-TP: " + k, n) for k, n in sorted(r.iso.stats.items())]
    rows += [("UDS: " + k, n) for k, n in sorted(r.uds.stats.items())]
    rows += [("TP2.0: " + k, n) for k, n in sorted(r.tp.stats.items())]
    for name, counted in (("Flow control", r.iso.flow_control), (tr("Padding byte"), r.iso.padding)):
        for (can_id, direction), c in sorted(counted.items()):
            for v, n in c.most_common(5):
                rows.append((tr("{what} on {id}, {who}: {value}", what=name, id=can_id, who=sent_by(direction), value=v), n))
    return rows


def sent_by(direction):
    return tr("board") if direction == "T" else tr("received")


# --------------------------------------------------------------------- notes

def common_series(r):
    """The values of every DID, on the common time axis."""
    return {k: [(r.common(p[0], p[1]), p[2]) for p in s.points] for k, s in r.uds.series.items()}


def add_notes(r, csv_path=None, usb_path=None):
    """Notes from a file (time;note) or from the USB capture made during the same start of the board."""
    if usb_path:
        _notes_from_usb(r, usb_path)
    if csv_path:
        _notes_from_csv(r, csv_path)


def _notes_from_usb(r, path):
    usb = read_capture(path)
    boots = {s.info.get("boot"): i for i, s in enumerate(r.segments) if s.info.get("boot")}
    found = False
    for time, text, seg, t in usb.notes:
        boot = usb.segments[seg].info.get("boot") if seg is not None else None
        if boot in boots:
            offset = usb.segments[seg].offset
            r.notes.append((None, text, boots[boot], (time - offset) * 1e6 if offset is not None else t))
            found = True
    if not found:
        print(tr("No common note: the two files are not from the same start of the board."))
    elif r.absolute:
        # Notes without the PC's time: placed after the clock of this file.
        r.notes = [(r.common(s, t), x, s, t) if time is None else (time, x, s, t) for time, x, s, t in r.notes]


def _notes_from_csv(r, path):
    with open(path, encoding="utf-8-sig", errors="replace") as f:
        for row in csv.reader(f, delimiter=";"):
            if len(row) < 2:
                continue
            time = row[0].strip()
            if len(time) <= 12 and r.absolute and r.segments:       # only the hour: the day of the capture
                time = to_time(r.common(0, r.segments[0].t0))[:11] + time
            s = to_seconds(time)
            if s is not None and r.absolute:
                r.notes.append((s, row[1].strip(), 0, r.segments[0].t0))
            elif row[0].strip().lower() not in ("ora", "time"):
                print(tr("Note skipped (time not understood, or a capture without a clock): ") + row[0][:40])


def panel_notes(capture):
    """The file with the notes written in the live page, when there is one."""
    path = live.notes_path(capture)
    return path if os.path.exists(path) else None


# --------------------------------------------------------------- correlation

def candidate_header():
    return ("ECU", "DID", tr("Where"), tr("Formula"), tr("Largest error"), tr("Points used"), tr("Score (small = good)"))


def candidate_row(c):
    if c["kind"] == TABLE:
        formula = tr("table: ") + c["table"]
    else:
        formula = "x * %s %s %s" % (short_number(float(c["scale"]), 6), "-" if c["offset"] < 0 else "+",
                                    short_number(abs(float(c["offset"])), 3))
        if c["kind"] == FITTED:
            formula += tr(" (fitted from the points)")
    return (c["ecu"], c["key"], c["where"], formula, round(c["error"], 3),
            tr("{n} of {all}", n=c["points"], all=c["of"]), round(c["score"], 4))
