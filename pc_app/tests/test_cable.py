"""The files of the card over the cable, with a small board in this PC. No serial port is opened.

  python tests\\test_cable.py

The same with the real code of the board: test_board_firmware.py.
"""
import base64
import json
import os
import random
import threading
import unittest
from unittest import mock

from fake_board import Base, Board
from test_recorder import speed_frames

import board_find
import cable
import can_format as cf
import live_page
import serial_port
from board_api import BoardError
from board_link import BoardLink
from cable import Cable, CableLogs
from capture_file import read_capture
from recorder import Recorder

NAME = "LOG/20261217_120000.csv"


def line(body):
    return b"$%s*%04X\n" % (body, cf.crc16(body))


class CablePort:
    """Answers the commands as the board does; damage(n, line) may change or drop line number n."""

    def __init__(self, files=None, damage=lambda n, x: x):
        self.files, self.damage = files or {}, damage
        self.asked, self.copied, self.out, self.n, self.refusal = [], [], b"", 0, None
        info = Board()
        info.marker("INFO", fw="V13.7", mode="NORMAL")
        self.out = b"".join(info.b)

    def _say(self, body):
        self.n += 1
        self.out += self.damage(self.n, line(body)) or b""

    def write(self, command):
        assert serial_port.COMMAND.match(command), command
        self.asked.append(command.decode().strip())
        what, *words = self.asked[-1].split(" ")
        if what == "STOP":
            self.out = b""
            return
        tag = words[0].encode()
        if self.refusal and what != "LIST":
            return self._say(b"L,%s,NO,%s" % (tag, self.refusal))
        data, at = b"", 0
        if what == "LIST":
            data = json.dumps({"files": [{"name": k, "bytes": len(v), "kind": "log", "busy": False, "copied": k in self.copied} for k, v in self.files.items()]}).encode()
        elif what == "READ":
            data, at = self.files[words[1]], int(words[2])
        else:
            self.copied.append(words[1])
        while at < len(data):
            piece = data[at:at + 177]
            self._say(b"L,%s,%X,%s" % (tag, at, base64.b64encode(piece)))
            at += len(piece)
        self._say(b"L,%s,END,%d" % (tag, at))

    def read(self):
        if not self.out:
            threading.Event().wait(0.002)
        b, self.out = self.out[:1000], self.out[1000:]
        return b

    def close(self):
        pass


class Cabled(Base):
    data = bytes(range(256)) * 40

    def start(self, port):
        self.r = Recorder(lambda: port, os.path.join(self.d, "x.log"), "COM3", 0.01)
        self.r.start()

        def end():
            self.r.stop.set()
            self.r.join(5)
            self.r.f.close()
        self.addCleanup(end)
        for _ in range(500):
            if self.r.c.info.get("fw"):
                break
            threading.Event().wait(0.01)
        return self.r.cable

    def refused(self, word, do, *a):
        with self.assertRaises(BoardError) as e:
            do(*a)
        self.assertEqual(e.exception.word, word)


class Files(Cabled):
    def test_a_file_from_any_byte(self):
        port = CablePort({NAME: self.data})
        c = self.start(port)
        self.assertEqual([f["name"] for f in c.files()], [NAME])
        self.assertEqual(b"".join(c.file(NAME)), self.data)
        self.assertEqual(b"".join(c.file(NAME, 1234)), self.data[1234:])
        self.assertEqual(b"".join(c.file(NAME, len(self.data))), b"")
        c.copied(NAME, len(self.data))
        self.assertEqual(port.copied, [NAME])
        self.assertNotIn("STOP", port.asked)

    def test_lost_and_damaged_lines(self):
        """Lines that do not arrive, arrive cut or with a changed letter: the file is whole all the same."""
        luck = random.Random(61)

        def damage(_, x):
            return luck.choice((None, x[:40] + b"\n", x[:30] + b"~" + x[31:])) if luck.random() < 0.1 else x
        c = self.start(CablePort({NAME: self.data}, damage))
        self.assertEqual(len(c.files()), 1)
        self.assertEqual(b"".join(c.file(NAME)), self.data)
        self.assertEqual(self.r.c.bad, 0)

    def test_it_gives_up_when_nothing_gets_through(self):
        port = CablePort({NAME: self.data}, lambda n, x: x if b",END," in x else None)
        c = self.start(port)
        self.refused("cable", c.files)
        self.refused("cable", lambda: list(c.file(NAME)))
        self.assertEqual(len([x for x in port.asked if x != "STOP"]), 2 * cable.TRIES)

    def test_the_board_says_no_or_nothing(self):
        port = CablePort({NAME: self.data})
        c = self.start(port)
        port.refusal = b"engine"
        self.refused("engine", lambda: list(c.file(NAME)))
        port.refusal, port.damage = None, lambda n, x: None
        with mock.patch.object(cable, "ANSWER_S", 0.05):
            self.refused("cable", c.files)
        self.assertEqual([x[:4] for x in port.asked if x != "STOP"], ["READ", "LIST"])

    def test_the_cable_is_pulled_out(self):
        port = CablePort({NAME: self.data * 50})
        c = self.start(port)
        pieces = c.file(NAME)
        next(pieces)

        def gone():
            raise serial_port.PortLost("Windows error 22")
        port.read = gone
        self.refused("cable", lambda: list(pieces))
        self.refused("cable", Cable().files)                # never opened

    def test_a_copy_that_is_left_stops_the_board(self):
        port = CablePort({NAME: self.data * 50})
        pieces = self.start(port).file(NAME)
        next(pieces)
        pieces.close()
        for _ in range(200):
            if port.asked[-1] == "STOP":
                break
            threading.Event().wait(0.01)
        self.assertEqual(port.asked[-1], "STOP")

    def test_the_capture_keeps_only_its_own_lines(self):
        """In pieces of any size; what does not start a line is not one of ours."""
        b = speed_frames(Board(), 30)
        own = b"".join(b.b) + b"text with $L, inside\n$\n$X\n"
        lines, mixed = own.splitlines(True), b""
        for i, x in enumerate(lines):
            mixed += x + line(b"L,01,%X,QUJD" % i) * (i % 3)
        for size in (1, 2, 3, 7, 61, 5000):
            pieces = [mixed[i:i + size] for i in range(0, len(mixed), size)]
            r = Recorder(None, os.path.join(self.d, "p%d.log" % size))
            for x in pieces:
                r._receive(x)
            r.f.close()
            with open(r.path, "rb") as f:
                got = b"".join(x for x in f if not x.startswith(b"#PC"))
            self.assertEqual(got.replace(b"\n", b""), own.replace(b"\n", b""), size)
            self.assertEqual(r.c.frames, 60)
            self.assertEqual(read_capture(r.path).lost, 0)


class Logs(Cabled):
    def setUp(self):
        super().setUp()
        patch = mock.patch.object(board_find, "SETTINGS", os.path.join(self.d, "board.json"))
        patch.start()
        self.addCleanup(patch.stop)
        self.port = CablePort({NAME: self.data, "SHOT/DPF_20261217_120000.bmp": b"BM" * 999})

    def logs(self):
        self.start(self.port)
        return CableLogs(self.r, self.d)

    def test_by_itself_and_when_asked(self):
        x = self.logs()
        board_find.save(copy=False)
        x.step()
        self.assertEqual((x.state()["by"], x.state()["new"], x.state()["copied"]), ("cable", 2, 0))
        x.copy_now()
        x.step()
        self.assertEqual((x.state()["new"], x.state()["copied"], x.state()["error"]), (0, 2, ""))
        with open(os.path.join(self.d, *NAME.split("/")), "rb") as f:
            self.assertEqual(f.read(), self.data)
        self.port.files["LOG/20261217_130000.csv"] = b"1"
        board_find.save(copy=True)
        x.step()
        self.assertEqual(x.state()["copied"], 3)

    def test_an_older_board_is_never_asked(self):
        x = self.logs()
        self.r.c.info["fw"] = "V13.6"
        x.step()
        self.assertEqual((x.state(), self.port.asked), ({"old": "V13.6"}, []))
        self.r.c.info["fw"] = "V13.7-t1"
        x.step()
        self.assertEqual(x.state()["copied"], 2)

    def test_not_over_wifi(self):
        class OnlyReads:
            read, close = self.port.read, self.port.close
        self.start(OnlyReads())
        self.assertEqual(CableLogs(self.r, self.d).state(), {})

    def test_the_page_shows_them_and_asks_for_them(self):
        news = mock.Mock(logs={})
        link = BoardLink(self.d, self.d, news)
        self.assertEqual(link.state()["logs"]["by"], "")
        news.logs = {"old": "V13.6"}
        self.assertEqual((link.state()["logs"]["old"], link.state()["logs"]["new"]), ("V13.6", 0))
        x = self.logs()
        x.step()
        news.logs = x.state()
        self.assertEqual((link.state()["logs"]["by"], link.state()["logs"]["copied"], link.state()["logs"]["by_itself"]), ("cable", 2, True))
        self.assertTrue(link.command({"copy_now": True}))
        news.ask.assert_called_once_with({"copy_now": True})
        self.assertTrue(link.wishes.empty())
        link.board = mock.Mock()
        link._copy(True)                                    # Wi-Fi leaves them to the cable
        self.assertEqual(link.board.mock_calls, [])

    def test_the_wish_of_the_page(self):
        asked = []
        live_page.LivePage._listen([b"The live page: http://127.0.0.1:8713/\r\n", json.dumps({"copy_now": True}).encode() + b"\r\n", b'{"send": "x"}\n'], lambda: asked.append(1))
        self.assertEqual(asked, [1])


class Commands(Base):
    def test_only_these_reach_the_board(self):
        port = serial_port.WindowsPort.__new__(serial_port.WindowsPort)
        port.k, port.h = mock.Mock(), 1
        for good in (b"LIST 0A\n", b"READ FF LOG/20261217_120000.csv 0\n", b"DONE 01 SHOT/Trip_1.bmp 1234567890\n", b"STOP\n"):
            port.write(good)
            self.assertEqual(port.k.WriteFile.call_args[0][1], good)
        sent = port.k.WriteFile.call_count
        for wrong in (b"", b"STOP", b"STOP\nSTOP\n", b"LIST 0a\n", b"READ 01 LOG/x\n", b"READ 01 board.json 0\n", b"READ 01 LOG/../x 0\n\n", b"shot\n", b"0322F40C\n",
                      b"DONE 01 LOG/a b 1\n"):
            with self.assertRaises(ValueError):
                port.write(wrong)
        self.assertEqual(port.k.WriteFile.call_count, sent)


if __name__ == "__main__":
    unittest.main()
