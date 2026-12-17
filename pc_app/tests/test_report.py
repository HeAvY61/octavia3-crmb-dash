"""The report, the comparison and the search for known values.

  python tests\\test_report.py
"""
import contextlib
import csv
import io
import os
import random
import re
import unittest

from fake_board import T0, Base, Board, in_both_languages

import analyze
import correlate
import i18n
import report_data as rd
from can_format import to_time
from capture_file import read_capture
from comparison import compare
from isotp import two_byte_binary
from report import write_report


class Reports(Base):
    SEED, KEY = "DEADBEEF", "C0DEFACE"
    LONG_SEED, LONG_KEY = "A1B2C3D4E5F60718293A4B5C", "5C4B3A291807F6E5D4C3B2A1"

    def analyze(self, *arguments):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertEqual(analyze.main(["--lang", i18n.language(), *arguments, "--no-browser"]), 0)
        return out.getvalue()

    def vcds(self):
        b = Board()
        b.ask("1003"); b.answer("5003003201F4")
        b.ask("2703"); b.answer("6703" + self.SEED)
        b.ask("2704" + self.KEY); b.answer("6704")
        b.ask("2711"); b.answer("6711" + self.LONG_SEED, flow_control="R")
        b.ask("2712" + self.LONG_KEY); b.answer("7F2735")
        # The same exchange with a lost frame.
        b.ask("2711"); b.answer("6711" + self.LONG_SEED, flow_control="R"); del b.b[-2]
        line = b.b[-1]
        b.b[-1] = line[:-8] + b"0" + line[-7:]           # and a bad one
        for i in range(20):
            b.ask("22F40C", dt=0.09); b.answer("62F40C0C%02X" % i)
            b.ask("221ABE", dt=0.01); b.answer("621ABE%02X" % i)
        b.sync()
        return b

    def ours(self):
        b = Board()
        for i in range(20):
            b.ask("22F40C", d="T", dt=0.2); b.answer("62F40C0C%02X" % i, dt=0.02)
        b.ask("221AC8", d="T"); b.answer("7F2231")
        b.ask("221ABE", d="T"); b.answer("7F227F")
        return b

    @in_both_languages
    def test_seed_and_key_appear_nowhere(self):
        a, b = self.write(self.vcds().b, "a.log"), self.write(self.ours().b, "b.log")
        folders = ("r", "c1", "c2")
        out = self.analyze("report", a, "--output", os.path.join(self.d, "r"))
        out += self.analyze("compare", a, b, "--output", os.path.join(self.d, "c1"))
        out += self.analyze("compare", b, a, "--output", os.path.join(self.d, "c2"))
        everything = {folder + "/" + k: v for folder in folders for k, v in self.outputs(folder).items()}
        everything["stdout"] = out
        self.assertGreater(len(everything), 12)
        for name, x in everything.items():
            glued = re.sub(r"[^0-9A-F]", "", x.upper().replace("&#X27;", ""))
            for s in (self.SEED, self.KEY, self.LONG_SEED[:8], self.LONG_SEED[8:20], self.LONG_KEY[:8], self.LONG_KEY[8:20]):
                self.assertNotIn(s, glued, name)
                for i in range(0, len(s) - 4, 2):       # not even pieces of 3 bytes
                    self.assertNotIn(" ".join((s[i:i + 2], s[i + 2:i + 4], s[i + 4:i + 6])).strip(), x.upper(), name)
        self.assertIn(i18n.tr(" ** ({n} bytes masked)", n=4), everything["r/" + i18n.tr("messages.csv")])
        self.assertIn(i18n.tr("wrong key"), everything["r/" + i18n.tr("timeline.csv")])

    @in_both_languages
    def test_binary_only_for_two_bytes(self):
        b = Board()
        b.ask("22F40C"); b.answer("62F40C0C0A")
        b.ask("22F40D"); b.answer("62F40D20")
        b.ask("2714F5"); b.ask("2214F5"); b.answer("7F2231")
        self.analyze("report", self.write(b.b, "bin.log"))
        files, separator = self.outputs("bin" + i18n.tr("_report")), ";" if i18n.language() == "ro" else ","
        for name in ("messages.csv", "values_in_time.csv"):
            rows = files[i18n.tr(name)].splitlines()
            self.assertTrue(rows[0].endswith(separator + i18n.tr("binary")), name)
            filled = [x for x in rows[1:] if not x.endswith(separator)]
            self.assertEqual(len(filled), 1, name)
            self.assertIn("0C 0A", filled[0])
            self.assertTrue(filled[0].endswith(separator + "00001100 00001010"), filled[0])

    def test_binary(self):
        self.assertEqual(two_byte_binary(b"\xff\xfe"), "11111111 11111110")

    def test_comparison(self):
        a, b = self.write(self.vcds().b, "a.log"), self.write(self.ours().b, "b.log")
        d, _ = compare(a, b)
        self.assertTrue(any(x[0].startswith("10") for x in d.missing))
        self.assertFalse(any(x[1] == "1ABE" for x in d.missing))
        refused = {x[1]: x for x in d.refused}
        self.assertEqual(refused["1ABE"][6], "answer")
        self.assertIn("03", refused["1ABE"][7])
        self.assertEqual(refused["1AC8"][6], "not asked for")
        row = [x for x in csv.reader(io.StringIO(self.read("b_comparison", "times.csv"))) if x[1] == "F40C"][0]
        self.assertAlmostEqual(float(row[6]), 10, delta=0.1)
        self.assertAlmostEqual(float(row[7]), 20, delta=0.1)

    def test_empty_cells_stay_empty(self):
        b = Board()
        b.ask("22F40C")
        write_report(self.write(b.b))
        for name, text in self.outputs("c_report").items():
            self.assertNotIn("None", text, name)

    @in_both_languages
    def test_hostile_text(self):
        b = Board()
        b.ask("22F40C"); b.answer("62F40C0C0A")
        b.sync()
        evil = "<script>alert(1)</script><img src=x onerror='x'>"
        for note in (evil, "=HYPERLINK(\"http://x\")", "@SUM(1) ;\x1b[2J", evil + " 1", "{0} {text}", "<b>x 1", "<b>x 2", "<b>x 3"):
            b.pc("NOTE", note)
        b.text(b"<script>text from the board</script>\n")
        write_report(self.write(b.b, "a&b 'x'.log"))
        files = self.outputs("a&b 'x'" + i18n.tr("_report"))
        page = files[i18n.tr("report.html")]
        self.assertEqual(page.count("<script>"), 1)          # only ours
        self.assertNotIn("<img", page)
        self.assertNotIn("<b>", page)
        self.assertIn("&lt;script&gt;alert(1)", page)
        self.assertIn("{0} {text}", page)
        self.assertNotIn("text from the board", page)
        self.assertNotRegex(page, r"(?:src|href)=['\"]?https?:")
        for name, text in files.items():
            if name.endswith(".csv"):
                for row in csv.reader(io.StringIO(text), delimiter=";" if i18n.language() == "ro" else ","):
                    for cell in row:
                        if not re.fullmatch(r"-?\d+([.,]\d+)?", cell):
                            self.assertNotIn(cell[:1] or "x", "=+-@", (name, cell))

    def test_garbage(self):
        rnd, p = random.Random(7), Board()
        for _ in range(300):
            p.frame(rnd.choice("RT"), rnd.choice((0x7E0, 0x7E8, 0x7DF, 0x200, 0x201, 0x300, 0x710, 0x77A)),
                    bytes(rnd.choice((0, 1, 2, 3, 0x10, 0x21, 0x22, 0x27, 0x2C, 0x62, 0x67, 0x7F, 0x41, 0xA0, 0xD0, 0xFF))
                          for _ in range(rnd.randrange(9))))
        b = bytearray(b"".join(p.b))
        for _ in range(200):
            b[rnd.randrange(len(b))] = rnd.randrange(256)
        b += bytes(rnd.randrange(256) for _ in range(20000)) + b"A" * 50000
        b += b"#PC,9999-99-99T00:00:00.000,NOTE,x\n#PC,2026-12-15T10:00:00.000,SYNC,t=ZZ\n#PC,,,\n"
        _, path = write_report(self.write(bytes(b)))
        self.assertGreater(os.path.getsize(path), 1000)
        for empty in (b"", b"\n\n", b"text\n"):
            write_report(self.write(empty, "empty.log"))

    def test_notes_for_the_file_from_the_card(self):
        b = Board()
        for i in range(60):
            b.ask("225000", dt=0.09); b.answer("625000%02X" % (i // 10 * 5))
            if i % 10 == 5:
                b.pc("NOTE", "treapta %d" % (i // 10))
        b.sync()
        usb = self.write(b.b, "usb.log")
        card = self.write([line for line in b.b if not line.startswith(b"#PC")], "sd.log")
        r = read_capture(card)
        rd.add_notes(r, None, usb)
        c, _ = correlate.correlate(rd.common_series(r), correlate.group_notes(r.timed_notes())["treapta"], 0.3)
        self.assertEqual((c[0]["key"], c[0]["where"], c[0]["scale"], c[0]["offset"]), ("5000", "byte 1", 0.2, 0))
        out = self.analyze_correlation(card, usb)
        self.assertIn("5000  byte 1  x * 0.2 + 0", out)

    def analyze_correlation(self, card, usb):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            # The words of version 1.0 still work.
            self.assertEqual(analyze.main(["--lang", "en", "coreleaza", card, "--note-din", usb, "--eticheta", "Treapta", "--fereastra", "0.3"]), 0)
            self.assertEqual(analyze.main(["--lang", "en", "correlate", card, "--label", "angle"]), 1)
        return out.getvalue()

    def listening(self, label, steps, can_id, answer):
        """The board in Listening, another tester that asks one module, and notes typed in the page now and then."""
        b, notes = Board(), ["time;note"]
        for i, value in enumerate(steps):
            for k in range(15):
                b.ask("222203", 0x714, dt=0.3); b.answer("622203%04X" % (i * 37 % 200), 0x77E)
                b.ask(answer(value)[0], can_id, dt=0.3); b.answer(answer(value)[1], can_id + (0x6A if can_id < 0x7E0 else 8))
                b.frame("R", 0x17F00010, bytes.fromhex("2010000000000080"), True, 0.1)
                if k == 8:
                    notes.append("%s;%s %d" % (to_time(T0 + b.t), label, value))
            b.sync()
        capture = self.write(b.b, label + ".log")
        self.write("\n".join(notes), label + "_note.csv", "w")
        with contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertEqual(analyze.main(["--lang", "en", "correlate", capture, "--label", label]), 0)
        return out.getvalue().splitlines()[1]          # the best candidate

    @in_both_languages
    def test_the_car_is_named_without_its_vin(self):
        vin, car = "TMBZZZNEZG0000000", dict(make="Skoda", model="Octavia_3", year="2016", engine="CRMB", engine_name="2.0_TDI",
                                              gearbox="manual", proof="code+lists", limits="1")
        b = Board()
        b.marker("CAR", vin=vin, **car)
        b.ask("22F40C"); b.answer("62F40C1234")
        b.marker("CAR", vin=vin, **car)                       # said again when a file starts: one event only
        b.ask("22F40C"); b.answer("62F40C1234")
        r = read_capture(self.write(b.b))
        self.assertEqual(r.segments[0].info.get("car"), "Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual")
        out = self.analyze("report", os.path.join(self.d, "c.log"), "--output", os.path.join(self.d, "r"))
        files = self.outputs("r")
        for name, x in {**files, "stdout": out}.items():
            self.assertNotIn(vin, x, name)
            self.assertNotIn("vin=", x, name)
        self.assertEqual(files[i18n.tr("timeline.csv")].count("CAR Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual"), 1)

    def test_oil_shown_by_another_tester(self):
        best = self.listening("oil", (28, 35, 43, 52, 60, 66, 71, 80), 0x714, lambda c: ("22202F", "62202F%02X" % (c + 40)))
        self.assertIn("77E  202F  byte 1  x * 1 - 40", best)

    def test_lever_of_an_automatic_gearbox(self):
        code = {1: 0x08, 2: 0x07, 3: 0x06, 4: 0x05}                # P R N D
        best = self.listening("lever", (1, 2, 3, 4, 3, 2, 1, 4), 0x7E1, lambda n: ("223815", "623815%02X" % code[n]))
        self.assertIn("7E9  3815  byte 1", best)

    def test_language_before_or_after_the_command(self):
        for words in (["--lang", "en", "report", "x"], ["report", "x", "--lang", "en"], ["raport", "--lang", "en", "x"]):
            self.assertEqual(analyze.parser().parse_args(words).lang, "en", words)
        self.assertIsNone(analyze.parser().parse_args(["report", "x"]).lang)

    def test_files_dropped_on_the_launcher(self):
        self.assertEqual(analyze.with_command(["a.log"]), ["report", "a.log"])
        self.assertEqual(analyze.with_command(["a.log", "b.log"]), ["compare", "a.log", "b.log"])
        self.assertEqual(analyze.with_command(["compara", "a.log", "b.log"]), ["compara", "a.log", "b.log"])
        self.assertEqual(analyze.with_command(["a.log", "--no-browser"]), ["report", "a.log", "--no-browser"])


class Correlation(Base):
    def test_notes(self):
        self.assertEqual(correlate.label_value("Angle -12,1 degrees")[:2], ("angle", -12.1))
        self.assertEqual(correlate.label_value("treapta 0 punct mort")[:2], ("treapta", 0))
        self.assertIsNone(correlate.label_value("Bosch session"))
        self.assertIsNone(correlate.label_value("12.1"))

    def series(self, truth, n=1200):
        rnd = random.Random(3)
        s = {("7E8", "%04X" % (0x3000 + i)): [] for i in range(30)}
        s[("7E8", "TRUE")] = []
        for k in range(n):
            t = k * 0.1
            for c in s:
                s[c].append((t, truth(t) if c[1] == "TRUE" else bytes([k * 3 & 255, rnd.randrange(256), min(255, k // 8), 7])))
        return s

    def test_signed_angle(self):
        steps = [0, 12.1, 45.3, 90.0, -30.2, -90.4, 5.5, 60.1]
        c, text = correlate.correlate(
            self.series(lambda t: b"\x01" + int(round(steps[min(7, int(t // 10))] * 10)).to_bytes(2, "big", signed=True) + b"\x09"),
            [(i * 10 + 5, v, 0.1) for i, v in enumerate(steps)])
        self.assertEqual((c[0]["key"], c[0]["where"], c[0]["scale"], c[0]["offset"]), ("TRUE", "bytes 2-3 signed", 0.1, 0), c[:3])
        self.assertIn("good", text)

    def test_reversed_bytes(self):
        steps = [-300, 1200, 700, 90, -2000, 1500]
        c, _ = correlate.correlate(self.series(lambda t: steps[min(5, int(t // 10))].to_bytes(2, "little", signed=True)),
                                   [(i * 10 + 5, v, 1) for i, v in enumerate(steps)])
        self.assertEqual((c[0]["key"], c[0]["where"], c[0]["scale"]), ("TRUE", "bytes 1-2 reversed signed", 1))

    def test_offset(self):
        steps = [20, 45, 70, 90, 60, 30]
        c, _ = correlate.correlate(self.series(lambda t: bytes([steps[min(5, int(t // 10))] + 40])),
                                   [(i * 10 + 5, v, 1) for i, v in enumerate(steps)])
        self.assertEqual((c[0]["key"], c[0]["scale"], c[0]["offset"]), ("TRUE", 1, -40))

    def test_coded_gears(self):
        code, steps = {1: 8, 2: 3, 3: 12, 4: 1, 5: 9, 6: 5}, [1, 2, 3, 4, 5, 6, 5, 4, 3, 2]
        c, _ = correlate.correlate(self.series(lambda t: bytes([0x40, code[steps[min(9, int(t // 10))]]])),
                                   [(i * 10 + 5, v, 1) for i, v in enumerate(steps)])
        self.assertEqual(c[0]["key"], "TRUE")
        self.assertIn("table: 1=08", rd.candidate_row(c[0])[3])

    def test_too_few_values(self):
        c, text = correlate.correlate(self.series(lambda t: b"\x01"), [(5, 1, 1), (15, 2, 1)])
        self.assertEqual(c, [])
        self.assertIn("at least 3", text)


if __name__ == "__main__":
    unittest.main()
