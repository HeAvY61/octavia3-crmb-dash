"""The report of one capture: an HTML page and a CSV file for every table."""
import os
from collections import Counter

import correlate
import live
import report_data as rd
import uds_names
from capture_file import read_capture
from html_page import Page, chart
from i18n import number, tr
from isotp import id_text, two_byte_binary

CHARTS_MAX = 60
CANDIDATES_SHOWN = 15
LISTED_SERVICES = (0x01, 0x02, 0x09, 0x22, 0x2E, 0x2F, 0x31)


def write_report(capture, output=None, notes_csv=None, notes_usb=None, window=1.0):
    """-> (the capture read, the path of the page)"""
    folder = rd.output_folder(capture, output, tr("_report"))
    r = _read_and_list(capture, folder)
    rd.add_notes(r, notes_csv, notes_usb)
    notes = r.timed_notes()
    page = Page(tr("Capture {name}", name=os.path.basename(capture)))
    for text, problem in rd.health(r):
        page.text(text, "warn" if problem else "")
    page.text(tr("The seed and the key (27, 29) are hidden in the report. The raw file of the capture may contain them. "
                 "The report may contain the chassis number (VIN)."), "dim")
    _starts(page, r)
    _engine(page, r, capture)
    _timeline(page, r, notes, folder)
    _requests(page, r, folder)
    _values(page, r, folder)
    _sessions(page, r, folder)
    _known_values(page, r, notes, window, folder)
    _charts(page, r)
    _can_ids(page, r, folder)
    page.heading(tr("Protocol details"))
    page.table((tr("What"), tr("How many times")), rd.protocol_summary(r))
    path = os.path.join(folder, tr("report.html"))
    page.write(path)
    return r, path


def _read_and_list(capture, folder):
    """Reads the capture and writes every message while it passes."""
    header = (tr("start"), tr("board_seconds"), "ID", tr("sent_by"), tr("bytes"), tr("content"), tr("binary"))
    with rd.Csv(folder, tr("messages.csv"), header) as c:
        return read_capture(capture, lambda m: c.row(
            m.seg + 1, _six_decimals(m.t0 / 1e6), id_text(m.id, m.ext), rd.sent_by(m.dir), m.length, m.hex(4096), m.binary()))


def _six_decimals(x):
    return number(x, 6)


def _starts(page, r):
    page.heading(tr("Starts of the board"))
    page.table((tr("No"), tr("Beginning"), tr("Duration s"), "Firmware", tr("Mode"), tr("Time after"), tr("Missing")), [
        (i + 1, r.clock(r.common(i, s.t0), True), round((s.t1 - s.t0) / 1e6, 1), s.info.get("fw", "?"), s.info.get("mode", "?"),
         s.clock or "-", s.lost) for i, s in enumerate(r.segments)])


def _engine(page, r, capture):
    model = live.read_whole(capture)
    if model.comparisons:
        page.heading(tr("Comparison with the car's display"))
        page.table((tr("Time"), tr("What"), tr("Car"), tr("Ours"), tr("Difference %")),
                   [(r.clock(t), tr(name), round(car, 1), round(ours, 2), round(d, 1)) for t, name, car, ours, d in model.comparisons])
    state = model.engine.summary()
    if state:
        page.heading(tr("State of the engine"))
        page.text(tr("Only what was measured; it is not a verdict. Compare it between similar drives."), "dim")
        page.table((tr("Part"), tr("Result"), tr("Good to know")), state)


def timeline_header():
    return tr("Time"), "ECU", tr("Who"), tr("What"), tr("Details")


def timeline_row(r, event):
    seg, t, ecu, source, kind, text, _ = event
    return r.common(seg, t), ecu, uds_names.source_name(source), tr(kind), text


def _timeline(page, r, notes, folder):
    rows = [timeline_row(r, e) for e in r.uds.events] + [(t, "", tr("person"), tr("NOTE"), text) for t, text in notes]
    if r.absolute:
        rows += [(t, "", "PC", kind, text) for t, kind, text in r.pc]
    rows.sort(key=lambda e: e[0])
    rows = [(r.clock(e[0]), *e[1:]) for e in rows]
    page.heading(tr("Timeline"))
    page.text(tr("Sessions, refusals, dynamic DIDs, notes. The usual reads are in {file}.", file=tr("messages.csv")), "dim")
    page.table(timeline_header(), rows, file=tr("timeline.csv"))
    rd.write_csv(folder, tr("timeline.csv"), (tr("time"), "ecu", tr("who"), tr("what"), tr("details")), rows)


def _requests(page, r, folder):
    page.heading(tr("Services"))
    header = [a for a in rd.stat_header() if a != "DID / PID"]
    rows = [x[:3] + x[4:] for x in (rd.stat_row(k, s) for k, s in sorted(r.uds.service.items()))]
    page.table(header, rows)
    rd.write_csv(folder, tr("services.csv"), header, rows)

    page.heading(tr("DIDs and PIDs asked for"))
    rows = [rd.stat_row(k, s) for k, s in sorted(r.uds.stat.items()) if k[2] in LISTED_SERVICES]
    page.table(rd.stat_header(), rows, file=tr("did_requests.csv"))
    rd.write_csv(folder, tr("did_requests.csv"), rd.stat_header(), rows)


# -------------------------------------------------------------------- values

def _byte_summary(series):
    """lengths, minimum / maximum on every byte, the bytes that change (numbered from 1)"""
    lengths = {len(p[2]) for p in series.points}
    usual = Counter(len(p[2]) for p in series.points).most_common(1)[0][0]
    columns = list(zip(*[p[2] for p in series.points if len(p[2]) == usual]))
    low, high = [min(c) for c in columns], [max(c) for c in columns]
    return (", ".join("%d" % n for n in sorted(lengths)), bytes(low).hex(" ").upper(), bytes(high).hex(" ").upper(),
            ", ".join(str(i + 1) for i, (a, b) in enumerate(zip(low, high)) if a != b) or tr("none"))


def _value_row(ecu, key, series):
    known = uds_names.known_value(key)
    name, unit, formula, length = known or ("", "", None, None)
    good = [formula(x[2]) for x in series.points if len(x[2]) == length] if known else []
    return (ecu, key, name, len(series.points), *_byte_summary(series), min(good) if good else None,
            max(good) if good else None, unit, sum(1 for x in series.points if not x[5]))


def _values(page, r, folder):
    page.heading(tr("Received values, by byte"))
    page.text(tr("Bytes are numbered from 1, after the DID. F200#2 = dynamic DID, the second definition. 'deduced' = split from an "
                 "answer with several DIDs, without a confirmed length."), "dim")
    header = ("ECU", "DID", tr("Name"), tr("Answers"), tr("Lengths"), tr("Minimum by byte"), tr("Maximum by byte"),
              tr("Bytes that change"), tr("Minimum value"), tr("Maximum value"), tr("Unit"), tr("Deduced"))
    rows = [_value_row(ecu, key, s) for (ecu, key), s in sorted(r.uds.series.items())]
    page.table(header, rows, file=tr("did_values.csv"))
    rd.write_csv(folder, tr("did_values.csv"), header, rows)
    header = (tr("time"), tr("start"), tr("board_seconds"), "ecu", "did", tr("session"), tr("who"), "hex", tr("value"), tr("unit"),
              tr("sure"), tr("binary"))
    with rd.Csv(folder, tr("values_in_time.csv"), header) as c:
        for (ecu, key), s in sorted(r.uds.series.items()):
            known = uds_names.known_value(key)
            for seg, t, data, session, source, sure in s.points:
                good = known and len(data) == known[3]
                c.row(r.clock(r.common(seg, t), True).lstrip("+"), seg + 1, t / 1e6, ecu, key, uds_names.session_name(session),
                      uds_names.source_name(source), data.hex(" ").upper(), float(known[2](data)) if good else "",
                      known[1] if good else "", tr("yes") if sure else tr("deduced"), two_byte_binary(data))


def _sessions(page, r, folder):
    page.heading(tr("DIDs bound to a session"))
    header = ("ECU", "DID", tr("Answers in"), tr("Refused in"), tr("Conclusion"))
    rows = rd.session_bound_dids(r)
    page.table(header, rows)
    rd.write_csv(folder, tr("did_by_session.csv"), header, rows)


def _known_values(page, r, notes, window, folder):
    page.heading(tr("Search for known values"))
    series, groups = rd.common_series(r), correlate.group_notes(notes)
    with rd.Csv(folder, tr("correlation.csv"), (tr("note"), *rd.candidate_header())) as c:
        for label, points in sorted(groups.items()):
            found, text = correlate.correlate(series, points, window)
            page.text("%s: %s" % (label, text))
            rows = [rd.candidate_row(x) for x in found]
            if rows:
                page.table(rd.candidate_header(), rows[:CANDIDATES_SHOWN], len(rows), tr("correlation.csv"))
            for row in rows:
                c.row(label, *row)
    if not groups:
        page.text(tr("There are no notes with values. During the capture press n and write, for example: angle 12.1"), "dim")


def _how_to_draw(key, series):
    """(name, unit, function) for the chart of a series."""
    known = uds_names.known_value(key)
    if known and all(len(p[2]) == known[3] for p in series.points):
        return known[:3]
    lengths = {len(p[2]) for p in series.points}
    shortest = min(lengths)
    if shortest <= 4 and len(lengths) == 1:
        return tr("raw value"), "", uds_names.unsigned
    i = max(range(shortest), key=lambda j: len({p[2][j] for p in series.points}))
    return tr("byte {n}, raw", n=i + 1), "", lambda d: d[i]


def _charts(page, r):
    page.heading(tr("Values in time"))
    changing = [(k, s) for k, s in r.uds.series.items() if len(s.points) >= 5 and len({x[2] for x in s.points}) > 1]
    changing.sort(key=lambda x: (uds_names.known_value(x[0][1]) is None, -len(x[1].points)))
    drawn = []
    for (ecu, key), s in changing[:CHARTS_MAX]:
        name, unit, read = _how_to_draw(key, s)
        drawn.append(chart("%s %s" % (ecu, key), name + (" (%s)" % unit if unit else ""),
                           [(r.common(x[0], x[1]), read(x[2])) for x in s.points], r.clock))
    page.charts(drawn)
    if len(changing) > CHARTS_MAX:
        page.text(tr("There are {n} DIDs that change; here the first {shown}. All of them: {file}", n=len(changing), shown=CHARTS_MAX,
                     file=tr("values_in_time.csv")), "dim")


def _can_ids(page, r, folder):
    page.heading(tr("All CAN IDs"))
    header = ("ID", tr("Sent by"), tr("Frames"), tr("Usual interval ms"), tr("Lengths"), tr("Last data (only background traffic)"))
    rows = [(can_id, rd.sent_by(direction), i.n, i.intervals.most_common(1)[0][0] if i.intervals else None,
             ", ".join(str(x) for x in sorted(i.dlc)), i.data.hex(" ").upper() if i.data is not None else "")
            for (can_id, direction), i in sorted(r.ids.items())]
    page.table(header, rows, file=tr("can_ids.csv"))
    rd.write_csv(folder, tr("can_ids.csv"), header, rows)
