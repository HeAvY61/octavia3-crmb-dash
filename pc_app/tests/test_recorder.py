"""The recording: the port, the file, the keys, the status line. No serial port is opened.

  python tests\\test_recorder.py
"""
import contextlib
import ctypes
import glob
import io
import os
import re
import subprocess
import sys
import time
import unittest
from unittest import mock

from fake_board import APP, Base, Board, in_both_languages

import can_format as cf
import capture
import console
import i18n
import live_page
import serial_port
from capture_file import read_capture
from recorder import Counters, Recorder

REAL_SLEEP = time.sleep


class FakePort:
    """Pieces of data; None = the cable was pulled out."""

    def __init__(self, pieces):
        self.pieces = pieces

    def read(self):
        if not self.pieces:
            time.sleep(0.005)
            return b""
        x = self.pieces.pop(0)
        if x is None:
            raise serial_port.PortLost("Windows error 22")
        if callable(x):
            x()
            return b""
        return x

    def close(self):
        pass


def speed_frames(b, n, **k):
    for i in range(n):
        b.ask("22F40C", **k)
        b.answer("62F40C0C%02X" % i, **k)
    return b


class Port(Base):
    def test_dtr_and_rts_bits(self):
        """The places of the bits, checked with Windows (BuildCommDCBW opens no port)."""
        self.assertEqual(ctypes.sizeof(serial_port.DCB), 28)

        def windows(text):
            d = serial_port.DCB()
            d.DCBlength = 28
            self.assertTrue(ctypes.windll.kernel32.BuildCommDCBW(text, ctypes.byref(d)))
            return d
        off, dtr, rts = (windows("baud=115200 parity=N data=8 stop=1 dtr=%s rts=%s" % x)
                         for x in (("off", "off"), ("on", "off"), ("off", "on")))
        self.assertEqual(dtr.flags ^ off.flags, 1 << 4)
        self.assertEqual(rts.flags ^ off.flags, 1 << 12)
        n = serial_port.DCB()
        n.flags = 0xFFFFFFFF
        serial_port.prepare_dcb(n)
        self.assertEqual(n.flags, 1)
        self.assertNotEqual(n.XonChar, n.XoffChar)
        for d in (n, off):
            self.assertEqual((d.BaudRate, d.ByteSize, d.Parity, d.StopBits), (115200, 8, 0, 0))

    def test_one_place_writes_to_the_board(self):
        """What may be written is checked there: test_cable.py."""
        found = []
        for path in glob.glob(os.path.join(APP, "*.py")):
            with open(path, encoding="utf-8") as f:
                found += [os.path.basename(path)] * f.read().count("k.WriteFile(")
        self.assertEqual(found, ["serial_port.py"])


class Recording(Base):
    def recorder(self, open_port, name="x.log"):
        r = Recorder(open_port, os.path.join(self.d, name), "TEST", 0.01)
        self.addCleanup(r.f.close)
        return r

    def finish(self, r, ready):
        """Runs until ready() or 10 s, then stops."""
        r.start()
        limit = time.time() + 10
        while not ready() and time.time() < limit and r.is_alive():
            time.sleep(0.01)
        r.stop.set()
        r.join(5)
        self.assertFalse(r.is_alive())
        r.f.close()
        return r

    def test_disconnection_restart_and_notes(self):
        p, q = speed_frames(Board(t=50), 30), speed_frames(Board(t=0.5, boot="22222222"), 30)
        a, b = b"".join(p.b), b"".join(q.b)
        pieces = [a[i:i + 37] for i in range(0, len(a) - 20, 37)]
        sent = b"".join(pieces)
        ports = [FakePort(pieces[:5] + [lambda: r.note("treapta 2")] + pieces[5:] + [None]),     # in the middle of a line
                 None, None, FakePort([b])]

        def open_port():
            x = ports.pop(0)
            if x is None:
                raise serial_port.PortLost("it does not exist")
            return x
        r = self.recorder(open_port)
        self.finish(r, lambda: not ports and r.c.frames >= 119)
        self.assertIsNone(r.error)
        with open(r.path, "rb") as f:
            raw = f.read()
        # The bytes of the board are unchanged once the PC's lines are taken out.
        without_pc = b"".join(line for line in raw.splitlines(True) if not line.startswith(b"#PC"))
        self.assertIn(b, without_pc)
        self.assertEqual(without_pc.replace(b"\n", b""), (sent + b).replace(b"\n", b""))
        c = read_capture(r.path)
        self.assertEqual((len(c.segments), c.lost, c.absolute), (2, 0, True))
        self.assertEqual([n[1] for n in c.notes], ["treapta 2"])
        self.assertLessEqual(c.kinds["BAD"], 1)         # only the line broken by pulling out the cable
        self.assertEqual((r.c.disconnections, r.c.restarts), (1, 1))

    def test_restart_with_a_higher_number(self):
        """A short start, then another one where the PC connects late: these are not losses."""
        p, q = Board(t=60), speed_frames(Board(t=0.5, boot="22222222"), 100, dt=0.001)
        p.ask("22F40C")
        r = self.recorder(lambda: FakePort([b"".join(p.b) + b"".join(q.b[100:])]))
        self.finish(r, lambda: r.c.frames >= 103)
        self.assertEqual((r.c.lost, r.c.restarts), (0, 1))
        # The same when only "boot" shows the restart.
        r = self.recorder(None, "b.log")
        r._receive(cf.marker_line(5, 1000, "INFO", boot="1") + cf.marker_line(90, 9000, "INFO", boot="2"))
        self.assertEqual((r.c.lost, r.c.restarts), (0, 1))

    def test_the_page_gets_the_car_without_its_vin(self):
        r = self.recorder(None, "b.log")
        r._receive(cf.marker_line(5, 1000, "INFO", boot="1", fw="V13.9") +
                   cf.marker_line(6, 2000, "CAR", vin="TMBZZZNEZG0000000", make="Skoda", model="Octavia_3", year="2016",
                                  engine="CRMB", engine_name="2.0_TDI", gearbox="manual"))
        self.assertEqual(r.c.info.get("car"), "Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual")
        self.assertNotIn("TMBZZZNEZG0000000", repr(r.c.info))

    def test_pieces_that_never_end_with_a_new_line(self):
        a = b"".join(speed_frames(Board(), 60).b)
        cuts = [m.start() + 8 for m in re.finditer(b"\n", a)][:-1]
        pieces = [a[i:j] for i, j in zip([0] + cuts, cuts)]
        self.assertFalse(any(x.endswith(b"\n") for x in pieces))
        pieces.insert(20, lambda: r.note("unghi 12.1"))
        port = FakePort(pieces)
        r = self.recorder(lambda: port)
        self.finish(r, lambda: not port.pieces)
        c = read_capture(r.path)
        self.assertEqual([n[1] for n in c.notes], ["unghi 12.1"])
        self.assertEqual((c.segments[0].clock, c.lost), ("the PC's clock", 0))
        self.assertLessEqual(c.kinds["BAD"], 1)         # only the tail left when stopping
        with open(r.path, "rb") as f:
            lines = f.read().splitlines()
        i = [k for k, line in enumerate(lines) if b",NOTE," in line][0]
        self.assertEqual([cf.parse_line(lines[k])[0] for k in (i - 1, i + 1)], ["F", "F"])

    def test_port_in_use_and_full_disk(self):
        def in_use():
            raise serial_port.PortBusy("COM_FAKE")
        r = self.recorder(in_use)
        self.finish(r, lambda: "IN USE" in r.c.status)
        self.assertIsNone(r.error)

        class Full:
            def write(self, b):
                raise OSError(28, "No space left on device")

            def close(self):
                pass
        r = self.recorder(lambda: FakePort([b"abc\n"]), "y.log")
        r.f.close()
        r.f = Full()
        self.finish(r, lambda: r.error)
        self.assertIn("No space", r.error)

    def test_never_overwrites(self):
        self.write(b"x", "z.log")
        with self.assertRaises(FileExistsError):
            self.recorder(None, "z.log")

    @in_both_languages
    def test_words_of_the_file_do_not_depend_on_the_language(self):
        name = i18n.language() + ".log"
        r = self.recorder(lambda: FakePort(list(Board().b)), name)
        self.finish(r, lambda: r.c.bytes > 100)
        text = self.read(name)
        for words in (",CAPTURE,version=", ",PORT,open", ",STOP,bytes="):
            self.assertIn(words, text)

    def test_speed(self):
        """Lines read per second; the theoretical maximum of the bus is 10638."""
        line = cf.frame_line(0xABCDEF1, 0x123456789, "R", 0x7E8, bytes(8)) * 1000
        r = self.recorder(None)
        t = time.perf_counter()
        for _ in range(30):
            r._receive(line)
        v = 30000 / (time.perf_counter() - t)
        print("\n  the recorder handles %d frames/s (only the program, without USB)" % v)
        self.assertGreater(v, 15000)


class Console(Base):
    def keyboard(self):
        r = Recorder(None, os.path.join(self.d, i18n.language() + "k.log"))
        self.addCleanup(r.f.close)
        return r, console.Keyboard(r)

    @staticmethod
    def notes(r):
        found = []
        while not r.notes.empty():
            found.append(r.notes.get()[1])
        return found

    @in_both_languages
    def test_keys_that_write_a_note(self):
        r, k = self.keyboard()
        for key in "2Bx0":
            k.press(key)
        self.assertEqual(self.notes(r), [i18n.tr("gear 2"), i18n.tr("Bosch session"), i18n.tr("gear 0 neutral")])

    def test_typed_note(self):
        r, k = self.keyboard()
        t0 = r.time()
        for key in "nangle q1x\b2.1":
            k.press(key)
        time.sleep(0.05)
        k.press("\r")
        at, text = r.notes.get()
        self.assertEqual(text, "angle q12.1")
        self.assertLess(at - t0, 0.04)                     # the time of n, not that of Enter
        for key in ("n", "z", "\x1b", "n", "\r"):
            k.press(key)
        self.assertEqual(self.notes(r), [])

    def test_stop_needs_two_presses(self):
        _, k = self.keyboard()
        k.press("q")
        self.assertFalse(k.done)
        k.q_at -= 4
        k.press("q")
        self.assertFalse(k.done)
        k.press("q")
        self.assertTrue(k.done)

    @in_both_languages
    def test_status_line_fits(self):
        c = Counters()
        c.connected, c.frames, c.sent = True, 1234567, 12345
        c.board = {"usb_drop": "0", "sd_drop": "0", "twai_lost": "0"}
        self.assertLessEqual(len(console.status_line(c, 4505, time.monotonic())), 92)
        c.frames, c.sent = 99999, 999
        line = console.status_line(c, 500, time.monotonic())
        self.assertLessEqual(line.rindex(" | "), 79)          # only "sent" may go past the edge

    def test_advice(self):
        c = Counters()
        c.connected = True
        self.assertIsNone(console.advice(c, 5))
        self.assertIn("sends nothing", console.advice(c, 11))
        c.bytes = 10
        self.assertIn("not a CAN capture", console.advice(c, 11))
        c.info = {"fw": "V13"}
        self.assertIn("ignition", console.advice(c, 11))
        c.frames = 1
        self.assertIsNone(console.advice(c, 11))


class Program(Base):
    @in_both_languages
    def test_whole_program_simulated(self):
        b = speed_frames(Board(), 100)
        b.marker("STAT", rx=200, tx=0, twai_lost=0, usb_drop=3, sd_drop=0, bus_err=0)
        source, folder = self.write(b.b, "source.log"), os.path.join(self.d, "out_" + i18n.language())
        x = subprocess.run([sys.executable, "-B", os.path.join(APP, "capture.py"), "--lang", i18n.language(),
                            "--simulate", source, "--folder", folder, "--seconds", "2"], capture_output=True, timeout=60)
        self.assertEqual(x.returncode, 0, x.stderr)
        out = x.stdout.decode("utf-8")
        self.assertIn("Port: SIMULATION", out)
        for text in (("Cadre: 200, stricate: 0, lipsa: 0", "stricate 0 lipsa 0 | placa USB 3 SD 0 CAN 0") if i18n.language() == "ro" else
                     ("Frames: 200, bad: 0, lost: 0", "bad 0 lost 0 | board USB 3 SD 0 CAN 0")):
            self.assertIn(text, out)
        name, = os.listdir(folder)
        with open(os.path.join(folder, name), "rb") as f:
            self.assertEqual(b"".join(line for line in f if not line.startswith(b"#PC")), b"".join(b.b))

    def test_wrong_port(self):
        with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
            capture.arguments(["--port", "LPT1"])

    def test_the_capture_starts_the_page(self):
        with mock.patch.object(live_page.subprocess, "Popen") as run:
            capture.start_page("x.log")
            command = run.call_args[0][0]
            self.assertEqual(command[-5:], ["--lang", "en", "--from-capture", "--file", "x.log"])
            self.assertTrue(os.path.exists(command[2]))
            run.side_effect = OSError("missing")
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertIsNone(capture.start_page("x.log"))       # the capture goes on

    def test_after_the_stop_the_page_waits_for_a_key_or_its_window(self):
        page = mock.Mock(closed=False)
        with mock.patch("msvcrt.kbhit", side_effect=[True, False, False, True]), contextlib.redirect_stdout(io.StringIO()), \
                mock.patch("msvcrt.getwch", side_effect=iter("qx")):    # a q left over, then the real key
            capture.close_page(page)
            page.process.terminate.assert_called_once_with()
            capture.close_page(None)                                 # the page did not start: waits for nothing
            capture.close_page(mock.Mock(closed=True))               # its window is already closed
        with mock.patch("msvcrt.kbhit", return_value=False), contextlib.redirect_stdout(io.StringIO()):
            type(page := mock.Mock()).closed = mock.PropertyMock(side_effect=[False, False, True])
            capture.close_page(page)


class FakePage:
    """A page that is closed after a few looks."""
    broken = False

    def __init__(self, looks):
        self.looks, self.told = looks, []

    @property
    def closed(self):
        self.looks -= 1
        return self.looks < 0

    def tell(self, text, bad=False, logs=None):
        self.told.append((text, bad))


class OnlyThePage(Base):
    """The black window is gone: the page says what it said, and closing the page ends everything."""

    def setUp(self):
        super().setUp()
        patch = mock.patch.object(capture.time, "sleep")
        patch.start()
        self.addCleanup(patch.stop)

    def follow(self, recorder, *pages):
        with mock.patch.object(capture, "LivePage", side_effect=pages):
            capture.follow_page(recorder, "x.log", "en", mock.Mock())

    def test_the_page_says_why_nothing_comes(self):
        c = Counters()
        c.status = "PORT IN USE"
        page = FakePage(2)
        self.follow(mock.Mock(c=c, error=None), page)
        self.assertEqual(page.told, [("PORT IN USE", False)] * 2)
        c.connected = True
        page = FakePage(1)
        self.follow(mock.Mock(c=c, error=None), page)
        self.assertEqual(page.told, [("", False)])
        page = FakePage(1)
        self.follow(mock.Mock(c=c, error="disk full"), page)
        self.assertIn("disk full", page.told[0][0])
        self.assertTrue(page.told[0][1])

    def test_a_broken_page_is_started_again_but_not_for_ever(self):
        bad, good = FakePage(9), FakePage(1)
        bad.broken = True
        r = mock.Mock(c=Counters(), error=None)
        with mock.patch.object(capture, "TOO_SOON_S", -1):
            self.follow(r, bad, good)
        self.assertTrue(good.told)
        with self.assertRaises(RuntimeError):
            self.follow(r, bad)

    def test_closing_the_page_saves_the_capture(self):
        port = FakePort([b"".join(speed_frames(Board(), 5).b)])
        with mock.patch.object(capture.network_port, "open_any", return_value=port), mock.patch.object(capture, "LivePage", return_value=FakePage(400)), \
                mock.patch.object(capture.time, "sleep", side_effect=lambda _: REAL_SLEEP(0.002)), contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(capture.main(["--hidden", "--lang", "en", "--folder", self.d]), 0)
        name, = os.listdir(self.d)
        text = self.read(name)
        self.assertEqual(text.count("$F,"), 10)
        self.assertIn(",STOP,", text.splitlines()[-1])

    def test_the_black_window_goes_only_when_the_page_takes_its_place(self):
        with mock.patch.object(capture.window, "start_hidden") as hidden, mock.patch.object(capture, "Recorder") as recorder:
            self.assertEqual(capture.main(["--port", "COM99"]), 0)
            self.assertEqual(hidden.call_args[0][1], ["--port", "COM99"])
            recorder.assert_not_called()
            hidden.reset_mock()
            recorder.side_effect = InterruptedError
            for stays in (["--console"], ["--no-panel"], ["--seconds", "1"], ["--hidden"]):
                with self.assertRaises(InterruptedError), contextlib.redirect_stdout(io.StringIO()):
                    capture.main([*stays, "--port", "COM99", "--folder", self.d])
            hidden.assert_not_called()


if __name__ == "__main__":
    unittest.main()
