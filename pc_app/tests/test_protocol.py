"""The format of the capture and the reading of the diagnostic protocols.

  python tests\\test_protocol.py
"""
import os
import random
import re
import shutil
import subprocess
import unittest

from fake_board import ROOT, T0, Base, Board

import can_format as cf
import report_data as rd
from capture_file import read_capture
from correlate import group_notes
from follower import newest_capture


class Format(Base):
    def document(self, name="FORMAT.md"):
        with open(os.path.join(ROOT, "docs", name), encoding="utf-8") as f:
            return f.read()

    def examples(self, name):
        return [line.strip().encode() for line in self.document(name).splitlines() if re.match(r"    \$[FM],[0-9A-F]", line)]

    def test_crc(self):
        self.assertEqual(cf.crc16(b"123456789"), 0x29B1)

    def test_the_car_marker(self):
        """V13.9: who the car is. The VIN stays in the file; the text shown has none."""
        body = ("M,A,7A120,CAR,vin=TMBZZZNEZG0000000;make=Skoda;model=Octavia_3;year=2016;engine=CRMB;"
                "engine_name=2.0_TDI;gearbox=manual;proof=code+lists;limits=1")
        kind, x = cf.parse_line(("$%s*%04X\n" % (body, cf.crc16(body.encode()))).encode())
        self.assertEqual((kind, x.name, x.fields["vin"], x.fields["model"]), ("M", "CAR", "TMBZZZNEZG0000000", "Octavia_3"))
        self.assertEqual(cf.car_text(x.fields), "Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual")
        self.assertEqual(cf.car_text({"engine": "CXXB", "engine_name": "1.6_TDI", "gearbox": "automatic", "gearbox_name": "DSG_7_DQ200"}),
                         "1.6 TDI CXXB, DSG 7 DQ200")
        self.assertEqual(cf.car_text({"vin": "TMBZZZNEZG0000000", "gearbox": "unknown", "proof": "none", "limits": "0"}), "")
        self.assertEqual(cf.car_text({}), "")

    def test_examples_of_the_documents(self):
        lines = self.examples("FORMAT.md")
        self.assertEqual(lines, self.examples("FORMAT_EN.md"))
        ex = [cf.parse_line(line) for line in lines]
        self.assertEqual([k for k, _ in ex], ["M", "M", "F", "F", "F", "F", "F", "F", "M", "M"])
        c = ex[2][1]
        self.assertEqual((c.seq, c.t, c.dir, c.id, c.ext, c.data.hex()), (2, 0x1E8480, "T", 0x7E0, False, "0322f40c55555555"))
        self.assertTrue(ex[4][1].masked)
        self.assertTrue(ex[5][1].rtr)
        self.assertEqual(ex[6][1].data, b"")
        self.assertTrue(ex[7][1].ext)

    def test_any_changed_byte_is_seen(self):
        line = cf.frame_line(77, 123456789, "R", 0x7E8, bytes.fromhex("0562F40C0C0A5555")).rstrip()
        for i in range(len(line)):
            for x in range(1, 256):
                wrong = line[:i] + bytes([line[i] ^ x]) + line[i + 1:]
                self.assertNotIn(cf.parse_line(wrong)[0], ("F", "M"), wrong)
        for i in range(1, len(line)):
            self.assertNotIn(cf.parse_line(line[:i])[0], ("F", "M"))
            self.assertNotIn(cf.parse_line(line[i:])[0], ("F", "M"))
        self.assertEqual(cf.parse_line(line)[1].seq, 77)

    def test_text_stuck_before_the_line(self):
        line = cf.frame_line(1, 2, "R", 0x7E8, b"\x01")
        self.assertEqual(cf.parse_line(b"LVGL: price 5$ free" + line)[0], "F")
        self.assertEqual(cf.parse_line(line[:20] + line)[0], "F")
        self.assertEqual(cf.parse_line(b"CAN: started at 500 kbit/s")[0], "TXT")

    def test_impossible_values(self):
        for body in ("F,1,2,R,FFF,0,", "F,1,2,R,7E8,2,01", "F,1,2,R,7E8,9,", "F,1,2,R,FFFFFFFF,0,", "F,1,2,Q,7E8,0,", "Z,1,2"):
            self.assertNotIn(cf.parse_line(cf.close_line(body))[0], ("F", "M"), body)

    @unittest.skipUnless(shutil.which("gcc"), "no gcc")
    def test_c_code_of_the_document(self):
        code = re.search(r"```c\n(.*?)```", self.document(), re.S).group(1)
        rnd, cases, expected = random.Random(4), [], b""
        for _ in range(200):
            ext, rtr, n = rnd.random() < .4, rnd.random() < .1, rnd.randrange(9)
            data, masked = bytes(rnd.randrange(256) for _ in range(n)), 0 if rtr else rnd.randrange(n + 1)
            seq, t = rnd.getrandbits(32), rnd.getrandbits(rnd.choice((4, 33, 64)))
            can_id, d = rnd.getrandbits(29 if ext else 11), rnd.choice("RT")
            expected += cf.frame_line(seq, t, d, can_id, data, ext, rtr, masked=masked)
            bits = sum(1 << j for j in range(n - masked, n))
            cases.append("{const uint8_t d[]={%s};fwrite(b,1,can_line(b,%du,%dull,'%s',%d,%du,%d,%d,d,%d),stdout);}" % (
                ",".join(map(str, data)) or "0", seq, t, d, rtr, can_id, ext, n, bits))
        src = self.write((code + "\nint main(void){char b[72];\n" + "\n".join(cases) + "\nreturn 0;}\n").encode(), "t.c")
        exe = os.path.join(self.d, "t.exe")
        subprocess.run(["gcc", "-Wall", "-Wextra", "-Werror", "-O1", src, "-o", exe], check=True)
        self.assertEqual(subprocess.run([exe], capture_output=True, check=True).stdout.replace(b"\r\n", b"\n"), expected)


class OldCaptures(Base):
    """Up to version 3.2 the lines of the PC had Romanian words, and the files another name."""
    OLD = (("CAPTURA", "versiune=3.2;port=COM3"), ("PORT", "deschis"), ("NOTA", "angle 7"), ("PORT", "pierdut: x"), ("STOP", "octeti=10;cadre=2"))
    NEW = (("CAPTURE", "version=3.2;port=COM3"), ("PORT", "open"), ("NOTE", "angle 7"), ("PORT", "lost: x"), ("STOP", "bytes=10;frames=2"))

    def test_the_same_lines(self):
        for old, new in zip(self.OLD, self.NEW):
            kind, line = cf.parse_line(cf.pc_line(T0, *old))
            self.assertEqual((kind, line.kind, line.text), ("PC", *new))
            self.assertEqual(cf.parse_line(cf.pc_line(T0, *new))[1].text, new[1])

    def test_a_note_is_not_translated(self):
        for text in ("deschis", "versiune=1;octeti=2", "pierdut: cheia"):
            self.assertEqual(cf.parse_line(cf.pc_line(T0, "NOTA", text))[1].text, text)

    def test_the_same_drive(self):
        seen = []
        for words in (self.OLD, self.NEW):
            b = Board()
            for kind, text in words[:3]:
                b.b.append(cf.pc_line(T0, kind, text))
            b.ask("22F40C"); b.answer("62F40C0C0A")
            b.sync()
            r = read_capture(self.write(b.b, "x.log"))
            seen.append((r.pc, [x[1] for x in r.notes], r.messages, dict(r.kinds)))
        self.assertEqual(seen[0], seen[1])

    def test_the_newest_by_either_name(self):
        for i, name in enumerate(("captura_20261216_100000.log", "capture_20261217_100000.log", "captura_20261217_110000.log")):
            path = self.write(b"", name)
            os.utime(path, (T0 + i, T0 + i))
            self.assertEqual(newest_capture(self.d), path)


class Protocol(Base):
    def capture(self, b):
        return read_capture(self.write(b.b if isinstance(b, Board) else b))

    @staticmethod
    def values(r, ecu="7E8"):
        return {k: [p[2].hex() for p in s.points] for (e, k), s in r.uds.series.items() if e == ecu}

    def test_a_gap_cuts_only_the_message_it_hits(self):
        b = Board()
        long = "62F190" + "41" * 17
        b.ask("22F190"); b.answer(long, flow_control="R")
        b.ask("22F190"); b.answer(long, flow_control="R")
        del b.b[-1]                       # the last consecutive frame is missing
        b.ask("22F40C"); b.answer("62F40C0C0A")
        r = self.capture(b)
        self.assertEqual(r.lost, 1)
        self.assertEqual({k: len(v) for k, v in self.values(r).items()}, {"F190": 1, "F40C": 1})
        s = r.uds.stat[("R", "7E8", 0x22, "F190")]
        self.assertEqual((s.requests, s.ok, s.unanswered, len(s.latency)), (2, 1, 0, 1))      # a loss is not "no answer"

    def test_bad_lines(self):
        b = Board()
        for _ in range(50):
            b.ask("22F40C"); b.answer("62F40C0C0A")
        for i in range(10, 90, 9):
            b.b[i] = b.b[i][:15] + b"?" + b.b[i][16:]
        r = self.capture(b)
        n = len(range(10, 90, 9))
        self.assertEqual((r.kinds["BAD"], r.lost), (n, n))
        self.assertEqual(set(self.values(r)["F40C"]), {"0c0a"})

    def test_interleaved_messages_and_two_testers(self):
        b = Board()
        x1, x2 = b.frames(bytes.fromhex("62F190" + "31" * 17)), b.frames(bytes.fromhex("62F187" + "32" * 17))
        b.ask("22F190", 0x7E0); b.ask("22F187", 0x710)
        for x, y in zip(x1, x2):
            b.frame("R", 0x7E8, x); b.frame("R", 0x77A, y)
        # Two testers write long messages on 7E0 at the same time.
        x1, x2 = (b.frames(bytes.fromhex("22" + s)) for s in ("F40CF40DF405F40F", "1111111211131114"))
        for x, y in zip(x1, x2):
            b.frame("R", 0x7E0, x); b.frame("T", 0x7E0, y)
        r = self.capture(b)
        self.assertEqual(self.values(r)["F190"], ["31" * 17])
        self.assertEqual(self.values(r, "77A")["F187"], ["32" * 17])
        self.assertEqual(r.uds.stat[("R", "7E8", 0x22, "F40F")].requests, 1)
        self.assertEqual(r.uds.stat[("T", "7E8", 0x22, "1114")].requests, 1)
        self.assertFalse(any(k.startswith("abandoned") for k in r.iso.stats))

    def test_pending_latency_and_no_answer(self):
        b = Board()
        b.ask("221234"); b.answer("7F2278", dt=0.02); b.answer("6212340102", dt=0.3)
        b.ask("221235"); b.answer("7F2231")
        b.ask("221236")
        b.ask("221237"); b.answer("62123701")
        stat = self.capture(b).uds.stat
        s = stat[("R", "7E8", 0x22, "1234")]
        self.assertEqual((s.ok, s.pending, s.unanswered), (1, 1, 0))
        self.assertAlmostEqual(s.latency[0], 320, delta=1)
        self.assertEqual(stat[("R", "7E8", 0x22, "1235")].refusals[0x31], 1)
        self.assertEqual(stat[("R", "7E8", 0x22, "1236")].unanswered, 1)

    def test_3e80_expects_no_answer(self):
        b = Board()
        for _ in range(5):
            b.ask("3E80", 0x700); b.ask("3E80")
        r = self.capture(b)
        self.assertTrue(all(s.unanswered == 0 for s in r.uds.stat.values()))
        self.assertEqual(r.uds.stat[("R", "700", 0x3E, "00")].requests, 5)

    def test_functional_request_answered_by_several_ecus(self):
        b = Board()
        b.ask("010C", 0x7DF); b.answer("410C0C0A"); b.answer("410C0C0B", 0x7E9)
        r = self.capture(b)
        self.assertEqual((self.values(r), self.values(r, "7E9")), ({"01:0C": ["0c0a"]}, {"01:0C": ["0c0b"]}))

    def test_sessions(self):
        b = Board()
        b.ask("1001"); b.answer("5001003201F4")
        b.ask("221111"); b.answer("7F2231")
        b.ask("222222"); b.answer("62222205")
        b.ask("1003"); b.answer("5003003201F4")
        b.ask("221111"); b.answer("6211110A")
        b.t += 7                                    # the session expires
        b.ask("221111"); b.answer("7F227F")
        r = self.capture(b)
        self.assertTrue(any("probably back" in e[5] for e in r.uds.events))
        d = {x[1]: x for x in rd.session_bound_dids(r)}
        self.assertTrue(d["1111"][4].startswith("yes"))
        self.assertIn("03", d["1111"][2])
        self.assertTrue(d["2222"][4].startswith("unknown"))

    def test_several_dids(self):
        b = Board()
        # The lengths are learned only later; the value of 1001 contains exactly "10 02".
        b.ask("2210011002"); b.answer("6210011002AA1002BB")
        b.ask("221001"); b.answer("6210011002AA")
        b.ask("221002"); b.answer("621002BB")
        self.assertEqual(self.values(self.capture(b)), {"1001": ["1002aa"] * 2, "1002": ["bb"] * 2})

    def test_ambiguous_dids_are_not_guessed(self):
        b = Board()
        b.ask("2210011002"); b.answer("621001AA1002BB1002CC")
        r = self.capture(b)
        self.assertEqual(self.values(r), {})
        self.assertTrue(any("unsure" in k for k in r.uds.stats))

    def test_deduced_dids_are_marked(self):
        b = Board()
        b.ask("2210011002"); b.answer("621001AA1002BB")
        self.assertEqual([x[5] for x in self.capture(b).uds.series[("7E8", "1001")].points], [False])

    def test_a_service_counts_messages_not_dids(self):
        b = Board()
        b.ask("221001"); b.answer("621001AA")
        b.ask("2210011002"); b.answer("621001AA1002BB")
        b.ask("2210011002"); b.answer("7F2231")
        b.ask("2210011002"); b.ask("221001"); b.answer("621001AA")
        s = self.capture(b).uds.service[("R", "7E8", 0x22, "")]
        self.assertEqual((s.requests, s.ok, sum(s.refusals.values()), s.unanswered, len(s.latency)), (5, 3, 1, 1, 4))

    def test_dynamic_did(self):
        b = Board()
        b.ask("2C03F200"); b.answer("6C03F200")
        b.ask("2C01F2001234010256780301"); b.answer("6C01F200")
        b.ask("22F200"); b.answer("62F200010203")
        b.ask("2C03F200"); b.answer("6C03F200")
        b.ask("2C01F20099990101"); b.answer("6C01F200")
        b.ask("22F200"); b.answer("62F20007")
        self.assertEqual(self.values(self.capture(b)), {
            "1234[pos 1, 2 bytes]": ["0102"], "5678[pos 3, 1 bytes]": ["03"], "9999[pos 1, 1 bytes]": ["07"],
            "F200#1": ["010203"], "F200#2": ["07"]})

    def test_tp20(self):
        b = Board()
        for can_id, digits in ((0x200, "01C00010000301"), (0x201, "00D00003400701"), (0x740, "A00F8AFF32FF"), (0x300, "A10F8AFF4AFF"),
                               (0x740, "1000021089"), (0x300, "B1"), (0x740, "A3"), (0x740, "A8"), (0x300, "A8"), (0x7E0, "A8" + "00" * 7)):
            b.frame("R", can_id, bytes.fromhex(digits))
        r = self.capture(b)
        text = " ".join(e[5] for e in r.uds.events)
        self.assertIn("the tester sends on 740, the module on 300", text)
        for op in ("A0", "A1", "A3", "A8"):
            self.assertTrue(any(k.startswith(op) for k in r.tp.stats), op)
        self.assertEqual(r.tp.stats["data frames / confirmations"], 2)
        self.assertEqual(r.messages, 0)
        self.assertIn("channel not seen", text)

    def test_restart_and_cut_tail(self):
        p, q = Board(t=100), Board(t=0.4, boot="11112222")
        p.ask("1003"); p.answer("5003003201F4")
        p.frame("R", 0x7E8, p.frames(b"\x62" * 20)[0], dt=0.001)       # a message that never ends
        q.ask("22F40C"); q.answer("62F40C0C0A")
        r = self.capture([*p.b, *q.b[:-1], q.b[-1][:25]])
        self.assertEqual((len(r.segments), r.lost, r.kinds["BAD"]), (2, 0, 1))
        self.assertNotIn("7E8", r.uds.session)
        self.assertEqual(r.iso.stats["abandoned: the board restarted"], 1)

    def test_time_of_the_card_and_notes_from_a_file(self):
        b = Board(t=10)
        b.marker("INFO", fmt=1, fw="V12.4", boot=b.boot, mode="LISTEN", rtc="2026-12-15T10:00:10", rtc_ok=1)
        b.ask("22F40C"); b.answer("62F40C0C0A")
        r = self.capture(b)
        self.assertTrue(r.absolute)
        self.assertEqual(r.clock(r.common(0, 11000000)), "10:00:11.000")
        for header in ("ora;nota", "time;note"):
            r.notes.clear()
            rd.add_notes(r, self.write((header + "\n10:00:12;angle 3,5\n").encode(), "n.csv"))
            self.assertEqual(group_notes(r.timed_notes())["angle"][0][:2], (T0 + 12, 3.5))


if __name__ == "__main__":
    unittest.main()
