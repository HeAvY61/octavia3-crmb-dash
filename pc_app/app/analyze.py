"""Analysis of a CAN capture (a file from the PC or from the SD card).

  python analyze.py                            the newest capture from the captures folder
  python analyze.py file.log                   HTML report + CSV files
  python analyze.py compare vcds.log board.log what VCDS asks for and we do not, refusals, times
  python analyze.py correlate file.log --label angle
  options: --notes points.csv   notes written by hand (time;note)
           --notes-from usb.log the notes of the USB capture, for the file from the card
"""
import argparse
import os
import sys

import correlate
import i18n
import report_data as rd
from app_info import CAPTURES_DIR
from capture_file import read_capture
from comparison import compare
from i18n import tr
from report import write_report

# The Romanian words of version 1.0 are still understood.
COMMANDS = {"report": ("raport",), "compare": ("compara",), "correlate": ("coreleaza",)}


def parser():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    i18n.add_argument(ap)
    sub = ap.add_subparsers(dest="command", required=True)
    report, comparing, correlating = (sub.add_parser(name, aliases=old) for name, old in COMMANDS.items())
    for x in (report, comparing, correlating):
        i18n.add_argument(x, default=argparse.SUPPRESS)       # accepted before and after the command
    for x in (report, correlating):
        x.add_argument("file")
        x.add_argument("--notes", "--note", help="CSV with time;note")
        x.add_argument("--notes-from", "--note-din", help="the USB capture from which the notes are taken")
        x.add_argument("--window", "--fereastra", type=float, default=1.0, help="seconds around the note")
    correlating.add_argument("--label", "--eticheta", required=True, help="the word in the note: angle, gear")
    comparing.add_argument("a", help="the VCDS capture")
    comparing.add_argument("b", help="the board's capture")
    for x in (report, comparing):
        x.add_argument("--output", "--iesire")
        x.add_argument("--no-browser", "--fara-browser", action="store_true")
    return ap


def newest_log():
    found = [os.path.join(CAPTURES_DIR, x) for x in os.listdir(CAPTURES_DIR)] if os.path.isdir(CAPTURES_DIR) else []
    return max((x for x in found if x.lower().endswith(".log")), key=os.path.getmtime, default=None)


def with_command(argv):
    """Files dropped on ANALIZEAZA.bat come without a command: one = report, two = comparison."""
    known = {*COMMANDS, *(old for names in COMMANDS.values() for old in names), "-h", "--help", "--lang"}
    if argv and argv[0] in known:
        return argv
    return ["compare" if len(argv) == 2 and not any(x.startswith("--") for x in argv) else "report", *argv]


def correlation(a):
    r = read_capture(a.file)
    rd.add_notes(r, a.notes, a.notes_from)
    groups, label = correlate.group_notes(r.timed_notes()), a.label.strip().lower()
    if label not in groups:
        print(tr("There are no notes '{label}'. Labels found: {found}", label=label, found=", ".join(groups) or tr("none found")))
        return 1
    found, text = correlate.correlate(rd.common_series(r), groups[label], a.window)
    print(text)
    for c in found:
        print("  ".join(str(x) for x in rd.candidate_row(c)))
    return 0


def main(argv=None):
    i18n.prepare_output()
    argv = list(sys.argv[1:] if argv is None else argv)
    if not argv:
        newest = newest_log()
        if not newest:
            i18n.choose()
            print(tr("There is no capture in {folder}", folder=CAPTURES_DIR))
            return 1
        argv = [newest]
    a = parser().parse_args(with_command(argv))
    i18n.choose(a.lang)
    comparing = a.command in ("compare", *COMMANDS["compare"])
    if not comparing and not a.notes:
        a.notes = rd.panel_notes(a.file)
    try:
        if a.command in ("correlate", *COMMANDS["correlate"]):
            return correlation(a)
        if comparing:
            path = compare(a.a, a.b, a.output)[1]
        else:
            path = write_report(a.file, a.output, a.notes, a.notes_from, a.window)[1]
    except OSError as e:
        print(tr("Cannot read or write: {why}", why=e))
        return 1
    print(tr("Done: {path}", path=path))
    if not a.no_browser:
        os.startfile(path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
