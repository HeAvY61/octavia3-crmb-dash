"""The application with the real answers of the board: its C++ code, built for this PC. No board is needed.

  python tests\\test_board_firmware.py

Needs g++ and the program of the board next to pc_app; without them the tests are skipped.
"""
import glob
import http.client
import json
import os
import re
import shutil
import socket
import subprocess
import tempfile
import threading
import time
import unittest
from unittest import mock

from fake_board import ROOT, Base
from fake_net_board import image

import board
import board_api
import board_find
import board_logs
import board_update
import network_port
from board_api import Board, BoardError
from cable import CableLogs
from capture_file import read_capture
from recorder import Recorder
from serial_port import COMMAND, PortLost

COMPILER = shutil.which("g++") or r"C:\Program Files\w64devkit\bin\g++.exe"


def source():
    """The newest program of the board that has this server."""
    found = [x for pattern in ("*/tests",) for x in glob.glob(os.path.join(ROOT, "..", *pattern.split("/"), "net_server.cpp"))]
    return max(found, key=lambda x: [int(n) for n in re.findall(r"\d+", x)], default=None)


def remove(path):
    """Windows may hold a program for a moment after it stopped; then it is left in the temporary folder."""
    for _ in range(50):
        try:
            return os.remove(path)
        except PermissionError:
            time.sleep(0.2)


def build():
    server = source()
    if server is None or not os.path.exists(COMPILER) or os.name != "nt":
        return None
    with open(server, encoding="utf-8") as f:
        command = next(x for x in f if x.startswith("// g++")).split()[2:-2]
    exe = os.path.join(tempfile.gettempdir(), "octavia3_net_server_%d.exe" % os.getpid())
    env = dict(os.environ, PATH=os.path.dirname(COMPILER) + os.pathsep + os.environ["PATH"])
    subprocess.run([COMPILER, *command, "-o", exe], cwd=os.path.dirname(os.path.dirname(server)), env=env, check=True)
    return exe


def content(size):
    return bytes((i * 2654435761 & 0xFFFFFFFF) >> 24 for i in range(size))


class SocketPort:
    """The cable: as WindowsPort, but to the program built here."""

    def __init__(self, port):
        self.s = socket.create_connection(("127.0.0.1", port), 5)
        self.s.settimeout(0.1)

    def read(self):
        try:
            data = self.s.recv(65536)
        except TimeoutError:
            return b""
        except OSError as e:
            raise PortLost(str(e)) from None
        if not data:
            raise PortLost("closed")
        return data

    def write(self, command):
        assert COMMAND.match(command), command
        self.s.sendall(command)

    def close(self):
        self.s.close()


class Firmware(Base):
    @classmethod
    def setUpClass(cls):
        cls.exe = build()
        if cls.exe is None:
            raise unittest.SkipTest("no g++ or no program of the board")
        cls.addClassCleanup(remove, cls.exe)

    def setUp(self):
        super().setUp()
        patch = mock.patch.object(board_find, "SETTINGS", os.path.join(self.d, "board.json"))
        patch.start()
        self.addCleanup(patch.stop)
        self.p = subprocess.Popen([self.exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        network, *cable = self.p.stdout.readline().split()          # cable: from V13.7 on
        self.address, self.cable_port = "127.0.0.1:" + network, int(cable[0]) if cable else None
        self.addCleanup(self.p.stdout.close)
        self.addCleanup(self.p.wait)
        self.addCleanup(self.p.kill)
        self.addCleanup(self.p.stdin.close)
        self.logs = os.path.join(self.d, "logs")
        self.tell("code 123456")
        board_find.save(address=self.address)
        self.board = board_find.find()
        board_find.pair(self.board, "123456")

    def tell(self, *commands):
        for x in commands:
            self.p.stdin.write(x + "\n")
            self.p.stdin.flush()
            self.assertEqual(self.p.stdout.readline(), "ok\n", x)

    def refused(self, word, do, *a):
        with self.assertRaises(BoardError) as e:
            do(*a)
        self.assertEqual(e.exception.word, word)

    def whole(self, name, size):
        with open(os.path.join(self.logs, *name.split("/")), "rb") as f:
            return f.read() == content(size)

    # --------------------------------------------------------------- tests

    def test_pairing(self):
        self.assertRegex(board_find.load()["key"], "^[0-9a-f]{64}$")
        about = self.board.hello()
        self.assertEqual((about["fw"], about["board"], about["paired"], about["pairing"]), ("V13.6", "ws-s3-lcd-5b", True, False))
        self.refused("closed", self.board.pair, "123456")
        self.tell("code 42")
        self.refused("code", self.board.pair, "000043")
        self.board.pair("000042")
        self.tell("forget")
        self.refused("key", self.board.status)

    def test_status(self):
        s = self.board.status()
        for name in ("fw", "uptime_s", "engine", "rssi", "heap_free", "heap_min", "psram_free", "clock", "crash"):
            self.assertIn(name, s)
        self.assertEqual((s["engine"], set(s["can"]), set(s["card"])), ("off", {"rx", "lost", "errors"}, {"state", "free_mb", "total_mb"}))
        self.tell("restart V13.6 0")                       # another boot: the application signs again by itself
        self.assertEqual(self.board.status()["engine"], "off")

    def test_files(self):
        self.tell("file LOG/20261216_115000.csv 300000", "file LOG/20261216_115000_EV.csv 10", "file LOG/CAN_20261216_115000.log 70000", "file LOG/LOG00001.csv 0")
        self.assertEqual(len(board_logs.copy_new(self.board, self.logs)), 3)
        self.assertTrue(self.whole("LOG/20261216_115000.csv", 300000) and self.whole("LOG/20261216_115000_EV.csv", 10) and self.whole("LOG/LOG00001.csv", 0))
        self.assertEqual(board_logs.copy_new(self.board, self.logs), [])
        self.assertEqual({x["name"]: x["copied"] for x in self.board.files()}["LOG/CAN_20261216_115000.log"], False)
        self.tell("engine running")
        self.refused("engine", list, self.board.file("LOG/20261216_115000.csv"))
        self.tell("engine off", "file LOG/LOG00002.csv 200000", "card bad 100000")
        self.refused("card", board_logs.copy_new, self.board, self.logs)
        self.tell("card good")
        self.wait_for_card()
        board_logs.copy_new(self.board, self.logs)          # goes on from where it stopped
        self.assertTrue(self.whole("LOG/LOG00002.csv", 200000))
        self.tell("ask misuse")

    def wait_for_card(self):
        for _ in range(200):                               # the board tries the card again after 5 s
            try:
                return self.board.files()
            except BoardError:
                time.sleep(0.1)
        return self.fail("the card did not come back")

    def test_many_files_and_a_restart_of_the_pc(self):
        self.tell(*("file LOG/LOG%05d.csv %d" % (i, i * 37) for i in range(1, 121)))
        self.assertEqual(len(self.board.files()), 120)
        started = time.monotonic()
        self.assertEqual(len(board_logs.copy_new(self.board, self.logs)), 120)
        self.assertLess(time.monotonic() - started, 60)
        self.assertEqual(board_logs.copy_new(Board(self.address, self.board.key), self.logs), [])

    def cable(self):
        """The recorder of the application, with a socket in place of the port of the cable."""
        if self.cable_port is None:
            self.skipTest("this program has no files over the cable")
        self.tell("restart V13.7 1", "kept", "can on")
        recorder = Recorder(lambda: SocketPort(self.cable_port), os.path.join(self.d, "capture_usb.log"), "COM3", 0.05)
        recorder.start()

        def end():
            recorder.stop.set()
            recorder.join(5)
            recorder.f.close()
        self.addCleanup(end)
        logs, limit = CableLogs(recorder, self.logs), time.monotonic() + 30
        while "by" not in logs.state() and time.monotonic() < limit:
            time.sleep(0.05)
        return recorder, logs, end

    def test_the_logs_over_the_cable(self):
        self.tell("file LOG/20261217_120000.csv 3000001", "file SHOT/DPF_20261217_120000.bmp 70000", "file LOG/CAN_20261217_120000.log 999")
        recorder, logs, end = self.cable()
        logs.step()
        s = logs.state()
        self.assertEqual((s["by"], s["copied"], s["new"], s["error"]), ("cable", 2, 0, ""))
        self.assertTrue(self.whole("LOG/20261217_120000.csv", 3000001) and self.whole("SHOT/DPF_20261217_120000.bmp", 70000))
        self.assertTrue(next(f for f in self.board.files() if f["name"] == "SHOT/DPF_20261217_120000.bmp")["copied"])     # Wi-Fi knows it too
        end()
        c = read_capture(recorder.path)                     # the capture that ran meanwhile is whole and has no file in it
        self.assertEqual((recorder.c.bad, recorder.c.lost, c.lost, c.kinds["BAD"]), (0, 0, 0, 0))
        self.assertGreater(recorder.c.frames, 100)
        with open(recorder.path, "rb") as f:
            self.assertNotIn(b"$L", f.read())

    def test_the_cable_with_the_engine_running(self):
        self.tell("file LOG/20261217_120000.csv 5000", "engine on")
        _, logs, _ = self.cable()
        logs.step()
        s = logs.state()
        self.assertEqual((s["copied"], s["new"], s["waits"], s["error"]), (0, 1, True, ""))
        self.tell("engine off")
        logs.step()
        s = logs.state()
        self.assertEqual((s["copied"], s["new"], s["waits"]), (1, 0, False))

    def test_the_cable_and_the_network_do_not_mix(self):
        self.tell("file LOG/20261217_120000.csv 3000000")
        recorder, logs, _ = self.cable()
        pieces = self.board.file("LOG/20261217_120000.csv")
        next(pieces)                                        # the network is reading
        self.refused("taken", recorder.cable.files)
        pieces.close()
        for _ in range(100):
            try:
                self.assertEqual(len(recorder.cable.files()), 1)
                break
            except BoardError:
                time.sleep(0.1)
        else:
            self.fail("the board did not come free")

    def test_live(self):
        self.tell("can on")
        recorder = Recorder(network_port.NetworkPort, os.path.join(self.d, "capture_1.log"), "WIFI", 0.05)
        recorder.start()
        end = time.monotonic() + 60         # as long as a slow PC needs
        while recorder.c.frames <= 100 and time.monotonic() < end:
            time.sleep(0.05)
        self.assertTrue(self.board.status()["live"]["on"])
        self.refused("taken", self.board.live)
        recorder.stop.set()
        recorder.join(5)
        recorder.f.close()
        self.assertEqual((recorder.c.bad, recorder.c.lost), (0, 0))
        self.assertGreater(recorder.c.frames, 100)
        for _ in range(1200):                              # the board sees that the PC left
            if not self.board.status()["live"]["on"]:
                break
            time.sleep(0.05)
        else:
            self.fail("live is still taken")
        self.tell("live off")
        self.refused("off", self.board.live)

    def run_update(self, data=None, version="V13.7", works=True):
        with open(os.path.join(self.d, "new.bin"), "wb") as f:
            f.write(data or image(version, size=1200000))
        steps = []

        def user():
            for _ in range(6000):
                if self.board2.ask("GET", "/v1/update")["state"] == "offered":
                    break
                time.sleep(0.01)
            self.tell("answer yes")
            for _ in range(6000):
                self.p.stdin.write("ask restarting\n")
                self.p.stdin.flush()
                if self.p.stdout.readline() == "ok\n":
                    break
                time.sleep(0.01)
            self.tell("restart %s %d" % (version if works else "V13.6", works))
            time.sleep(0.3)
            self.tell("kept")

        self.board2 = Board(self.address, self.board.key)
        t = threading.Thread(target=user, daemon=True)
        t.start()
        try:
            u = board_update.Update(self.board, board_update.Image(os.path.join(self.d, "new.bin")), lambda u: steps.append(u.step), lambda s: time.sleep(0.05))
            u.run()
        finally:
            t.join(10)
        return list(dict.fromkeys(steps))

    def test_a_new_version(self):
        self.assertEqual(self.run_update(), ["confirm", "send", "write", "restart", "trial", "done"])
        self.assertEqual(self.board.hello()["fw"], "V13.7")

    def test_the_new_version_does_not_work(self):
        self.refused("went_back", lambda: self.run_update(works=False))

    def test_not_accepted(self):
        with open(os.path.join(self.d, "new.bin"), "wb") as f:
            f.write(image())
        good = board_update.Image(os.path.join(self.d, "new.bin"))
        self.refused("confirm", self.board.send, "/v1/update", good.pieces, good.size, good.sha256)
        self.tell("engine running")
        self.refused("engine", board_update.Update(self.board, good).run)

    def test_strange_requests(self):
        """What is too long is answered by the server of ESP-IDF itself, not with JSON."""
        self.refused("unknown", self.board.ask, "GET", "/v1/send")
        self.refused("http", self.board.ask, "GET", "/v1/logs/LOG/" + "a" * 600)
        c = http.client.HTTPConnection(*self.address.split(":"), timeout=5)
        c.request("GET", "/v1/status", headers={"X-Dash-Sign": "a" * 2000})
        self.assertEqual(c.getresponse().status, 431)
        c.close()
        for text in (b"\r\n\r\n", b"GET\r\n\r\n", bytes(range(256)) * 8 + b"\r\n\r\n"):
            with socket.create_connection(self.address.split(":"), 5) as s:
                s.sendall(text)
                s.shutdown(socket.SHUT_WR)
                while s.recv(4096):
                    pass
        self.assertEqual(self.board.status()["engine"], "off")

    def test_the_command_line(self):
        self.tell("file LOG/LOG00001.csv 5000")
        import contextlib, io
        out = io.StringIO()
        with contextlib.redirect_stdout(out), mock.patch.object(board_logs, "LOGS_DIR", self.logs):
            self.assertEqual(board.main(["status", "--json"]), 0)
        self.assertEqual(json.loads(out.getvalue())["fw"], "V13.6")


if __name__ == "__main__":
    unittest.main()
