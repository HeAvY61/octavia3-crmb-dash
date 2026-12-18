"""A log written by V13.9 or older, with the names of V13.10 (English).

  python convert.py <LOG/20261215_081502.csv or ..._EV.csv> [result] [--texts <src/ui_text_ro.h>]

Without a result the new file is written beside the old one, with _en before .csv. The old file is not
changed. The numbers, the order of the columns and the units stay as they are; only the words change
(log_names.py). The reason of the DPF verdict and how a regeneration ended were the Romanian texts of the
screen: they are put back in English with the dictionary of the program, src/ui_text_ro.h.
"""
import pathlib
import re
import sys

import log_names as names

HERE = pathlib.Path(__file__).resolve().parent
TEXTS = [HERE.parent.parent / "Dashboard_5B/src/ui_text_ro.h"]
PAIR = re.compile(r'^\{"((?:[^"\\]|\\.)*)", "((?:[^"\\]|\\.)*)"\},$')
DAYS = re.compile(r"\b(\d+) (zi|de zile|zile) (\d+ h)\b")
REASON = 63  # up to V13.9 the reason was cut here


def screen_texts(path=None):
    """Romanian -> English, as the log writes them: on one line."""
    path = pathlib.Path(path) if path else next((p for p in TEXTS if p.exists()), None)
    texts = {}
    if path is None:
        return texts
    for line in path.read_text(encoding="utf-8").splitlines():
        pair = PAIR.match(line)
        if pair:
            english, romanian = (t.encode().decode("unicode_escape").replace("\n", " ") for t in pair.groups())
            texts.setdefault(romanian, english)
    return texts


def cells(line):
    """The cells of a line; a ; between quotes does not separate."""
    out, cell, quoted = [], "", False
    for letter in line:
        if letter == '"':
            quoted = not quoted
        if letter == ";" and not quoted:
            out.append(cell)
            cell = ""
        else:
            cell += letter
    return out + [cell]


def bare(cell):
    return cell[1:-1].replace('""', '"') if len(cell) >= 2 and cell[0] == cell[-1] == '"' else cell


def dressed(text):
    return '"' + text.replace('"', '""') + '"' if ";" in text or '"' in text else text


def event_text(kind, text, screen):
    if kind == "DPF":
        verdict = re.fullmatch(r"(.+?) -> (.+?): (.+)", text)
        if verdict and verdict[1] in screen and verdict[2] in screen:
            return "%s -> %s: %s" % (screen[verdict[1]], screen[verdict[2]], screen.get(verdict[3]) or names.text(verdict[3]))
    if kind in ("REGEN", "TRIP"):
        head, mark, rest = text.partition(";")
        if kind == "REGEN" and head in screen:
            text = screen[head] + mark + rest
        text = DAYS.sub(lambda m: "%s %s %s" % (m[1], "day" if m[2] == "zi" else "days", m[3]), text)
    return names.text(text)


def value_cell(cell, screen):
    text = bare(cell)
    if not text or re.fullmatch(r"[-\d,.: ]*", text):
        return cell
    if text in screen:
        return dressed(screen[text])
    if len(text) == REASON:
        whole = {english for romanian, english in screen.items() if romanian.startswith(text)}
        if len(whole) == 1:
            return dressed(whole.pop())
    new = names.cell(text)
    return dressed(names.text(text) if new == text and " " in text else new)


def header(line):
    return ";".join(names.column(name) for name in line.split(";"))


def event_line(line, screen):
    parts = cells(line)
    if len(parts) != 5:
        return line
    kind = parts[3]
    return ";".join(parts[:3] + [names.event_type(kind), dressed(event_text(kind, bare(parts[4]), screen))])


def value_line(line, screen):
    return ";".join(value_cell(cell, screen) for cell in cells(line))


def convert(text, screen):
    lines = [(line[:-1], "\r") if line.endswith("\r") else (line, "") for line in text.split("\n")]
    first = lines[0][0]
    if not first.startswith("data;ora;"):
        raise SystemExit("Not a log of V13.9 or older: the first line does not begin with data;ora;")
    one = event_line if first.split(";")[3:4] == ["tip"] else value_line
    out = [header(first) + lines[0][1]]
    out += [(one(line, screen) if line else line) + end for line, end in lines[1:]]
    return "\n".join(out)


def main(args):
    texts = None
    if "--texts" in args:
        at = args.index("--texts")
        texts = args[at + 1]
        del args[at:at + 2]
    if not 1 <= len(args) <= 2:
        raise SystemExit(__doc__)
    old = pathlib.Path(args[0])
    new = pathlib.Path(args[1]) if len(args) == 2 else old.with_name(old.stem + "_en" + old.suffix)
    if new.exists():
        raise SystemExit("%s exists; nothing was written" % new)
    screen = screen_texts(texts)
    if not screen:
        print("src/ui_text_ro.h was not found: the reasons of the DPF verdict stay in Romanian (--texts <file>)")
    new.write_bytes(convert(old.read_bytes().decode("latin-1"), screen).encode("latin-1"))
    print("%s -> %s" % (old, new))


if __name__ == "__main__":
    main(sys.argv[1:])
