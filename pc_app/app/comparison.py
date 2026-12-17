"""Compares a capture of VCDS (A) with one of the board (B): missing requests, refusals, times."""
import os
from collections import defaultdict

import report_data as rd
import uds_names
from capture_file import read_capture
from html_page import Page
from i18n import tr
from report import timeline_header, timeline_row
from uds import Stat

SESSION_EVENTS = ("SESSION", "REFUSAL", "DYNAMIC DID", "TESTER PRESENT")
SESSION_SERVICES = (0x10, 0x27)
EVENTS_SHOWN = 200


class Side:
    """The requests of one source, gathered by (service, key); when the source is missing, all of them."""

    def __init__(self, capture, source):
        self.r = read_capture(capture)
        chosen = source if any(k[0] == source for k in self.r.uds.stat) else None
        self.source = uds_names.source_name(chosen) if chosen else tr("all sources")
        self.stats = defaultdict(list)
        for k, s in self.r.uds.stat.items():
            if chosen is None or k[0] == chosen:
                self.stats[(k[2], k[3])].append((k[1], s))

    def total(self, key):
        t = Stat()
        for _, s in self.stats.get(key, []):
            t.requests += s.requests
            t.ok += s.ok
            t.unanswered += s.unanswered
            t.refusals += s.refusals
            t.latency += s.latency
            t.times += s.times
            t.sessions_ok += s.sessions_ok
            t.sessions_refused += s.sessions_refused
        t.times.sort()
        return t

    def ecus(self, key):
        return ", ".join(sorted({ecu for ecu, _ in self.stats[key]}))


def _name(key):
    return rd.service_label(key[0]), key[1]


def _result(s):
    if s.ok:
        return tr("answer")
    return tr("refusal: ") + rd.refusals_text(s.refusals) if s.refusals else tr("no answer")


class Differences:
    """What each side asks for and what it receives."""

    def __init__(self, a, b):
        self.everything, self.missing, self.extra, self.refused, self.times = [], [], [], [], []
        for key in sorted(set(a.stats) | set(b.stats)):
            self._add(key, a, b, a.total(key), b.total(key))

    def _add(self, key, a, b, sa, sb):
        name = _name(key)
        if not sb.requests:
            self.missing.append((*name, a.ecus(key), sa.requests, _result(sa), rd.typical_interval(sa),
                                 rd.sessions_text(sa.sessions_ok or sa.sessions_refused)))
            self.everything.append((tr("only in A"), *name, a.ecus(key), sa.requests, 0, _result(sa), ""))
        elif not sa.requests:
            self.extra.append((*name, b.ecus(key), sb.requests, _result(sb)))
            self.everything.append((tr("only in B"), *name, b.ecus(key), 0, sb.requests, "", _result(sb)))
        else:
            self.everything.append((tr("in both"), *name, b.ecus(key), sa.requests, sb.requests, _result(sa), _result(sb)))
            la, lb = rd.latency(sa), rd.latency(sb)
            self.times.append((*name, a.ecus(key), b.ecus(key), rd.typical_interval(sa), rd.typical_interval(sb),
                               la[1], lb[1], la[3], lb[3]))
        if sb.requests and (sb.refusals or not sb.ok):
            self.refused.append((*name, sb.requests, _result(sb), rd.refusals_text(sb.refusals), rd.sessions_text(sb.sessions_refused),
                                 _result(sa) if sa.requests else tr("not asked for"), rd.sessions_text(sa.sessions_ok)))


def compare(path_a, path_b, output=None):
    """-> (the differences, the path of the page)"""
    folder = rd.output_folder(path_b, output, tr("_comparison"))
    a, b = Side(path_a, "R"), Side(path_b, "T")
    d = Differences(a, b)
    page = Page(tr("Comparison: A against B"))
    page.text(tr("A (reference, VCDS): {file}, requests from: {who}", file=os.path.basename(path_a), who=a.source))
    page.text(tr("B (our board): {file}, requests from: {who}", file=os.path.basename(path_b), who=b.source))
    for name, side in (("A", a), ("B", b)):
        for text, problem in rd.health(side.r):
            page.text("%s: %s" % (name, text), "warn" if problem else "dim")
    if a.r.lost or b.r.lost:
        page.text(tr("Some frames were lost, so a request that is missing may only be unseen."), "warn")
    _difference_tables(page, d)
    _sessions(page, a.r, b.r)
    _write_files(folder, d)
    path = os.path.join(folder, tr("comparison.html"))
    page.write(path)
    return d, path


def _difference_tables(page, d):
    service, requests = tr("Service"), "DID / PID"
    page.heading(tr("Requests the board does not make"))
    page.table((service, requests, "ECU", tr("How many times in A"), tr("Result in A"), tr("Interval ms"), tr("Session in A")), d.missing)
    page.heading(tr("Refusals received by the board"))
    page.text(tr("When A gets an answer in another session, the session is the first thing to check."), "dim")
    page.table((service, requests, tr("Requests B"), tr("Result B"), tr("Codes B"), tr("Session of B at the refusal"), tr("Result A"),
                tr("Session of A with an answer")), d.refused)
    page.heading(tr("Differences in time"))
    page.text(tr("The latency is measured on the board, when it takes the frame out of the queue; it may include a few ms of waiting."), "dim")
    page.table((service, requests, "ECU A", "ECU B", tr("Interval A ms"), tr("Interval B ms"), tr("Median latency A"),
                tr("Median latency B"), tr("Maximum latency A"), tr("Maximum latency B")), d.times)
    page.heading(tr("Requests only the board makes"))
    page.table((service, requests, "ECU", tr("Requests"), tr("Result")), d.extra)


def _sessions(page, ra, rb):
    page.heading(tr("Sessions, in order"))
    for name, r in (("A", ra), ("B", rb)):
        chosen = [e for e in r.uds.events if e[4] in SESSION_EVENTS or e[6] in SESSION_SERVICES][:EVENTS_SHOWN]
        rows = [timeline_row(r, e) for e in chosen]
        page.text(name)
        page.table(timeline_header(), [(r.clock(row[0]), *row[1:]) for row in rows])
    page.heading(tr("Protocol details"))
    for name, r in (("A", ra), ("B", rb)):
        page.text(name)
        page.table((tr("What"), tr("How many times")), rd.protocol_summary(r))


def _write_files(folder, d):
    rd.write_csv(folder, tr("comparison.csv"), (tr("where"), tr("service"), "did", "ecu", tr("requests_A"), tr("requests_B"),
                                                tr("result_A"), tr("result_B")), d.everything)
    rd.write_csv(folder, tr("times.csv"), (tr("service"), "did", "ecu_A", "ecu_B", "interval_A_ms", "interval_B_ms", tr("median_latency_A"),
                                           tr("median_latency_B"), tr("maximum_latency_A"), tr("maximum_latency_B")), d.times)
