"""What the tab "Board" shows and does, with a fake board in this PC.

  python tests\\test_board_link.py
"""
import json
import os
import threading
import time
import unittest
import urllib.error
import urllib.request
from unittest import mock

from fake_net_board import NetBoard, free_port, image
from test_board import PAIRED, Net

import board_find
import board_link
import board_logs
import board_update
import i18n
import panel
from board_link import BoardLink


class Link(Net):
    files = {"LOG/20261216_115000.csv": b"1;2\n" * 5000, "LOG/CAN_20261216_115000.log": b"$F" * 999, "SHOT/DPF_1.bmp": b"BM" * 4000}

    def setUp(self):
        super().setUp()
        self.logs, self.firmware = os.path.join(self.d, "logs"), os.path.join(self.d, "firmware")
        os.mkdir(self.firmware)
        self.link = BoardLink(self.logs, self.firmware)
        for patch in (mock.patch.object(board_find, "DEFAULT", "127.0.0.1:%d" % free_port()), mock.patch.object(board_update, "ASK_S", 0.02)):
            patch.start()
            self.addCleanup(patch.stop)

    def do(self, **wish):
        self.assertTrue(self.link.command(wish), wish)
        self.link.step(0)
        return self.link.state()


class Settings(Net):
    """board.json is read every second by the page and by the capture, two programs, while a button saves it."""

    def test_saving_while_others_read(self):
        stop, wrong = threading.Event(), []

        def reader():
            while not stop.is_set():
                if board_find.load()["key"] != PAIRED:
                    wrong.append(1)
                time.sleep(0.001)
        readers = [threading.Thread(target=reader) for _ in range(4)]
        for x in readers:
            x.start()
        try:
            for i in range(300):
                board_find.save(live=bool(i % 2))
                self.assertEqual(board_find.load()["live"], bool(i % 2))
        finally:
            stop.set()
            for x in readers:
                x.join()
        self.assertEqual(wrong, [])

    def test_saving_waits_for_the_other_program(self):
        f = open(board_find.SETTINGS, "rb")             # as the capture does, outside of our line
        threading.Timer(0.3, f.close).start()
        start = time.monotonic()
        board_find.save(live=False)
        self.assertGreater(time.monotonic() - start, 0.2)
        self.assertEqual((board_find.load()["live"], board_find.load()["key"]), (False, PAIRED))

    def test_a_file_that_cannot_be_read_is_not_taken_for_an_empty_one(self):
        real = open

        def blocked(path, mode="r", **k):
            if path == board_find.SETTINGS and "w" not in mode:
                raise PermissionError("in use")
            return real(path, mode, **k)
        with mock.patch.object(board_find, "open", blocked, create=True), mock.patch.object(board_find, "PATIENCE_S", 0.05):
            with self.assertRaises(PermissionError):
                board_find.save(live=False)
            link = BoardLink(self.d, self.d)
            self.assertFalse(link.command({"live": False}))         # the page says that it was not done
            self.assertIn("in use", link.state()["why"])
        self.assertEqual(board_find.load()["key"], PAIRED)          # the pairing is still there


class States(Link):
    def test_first_time(self):
        board_find.forget()
        self.link.step(0)
        s = self.link.state()
        self.assertEqual((s["link"], self.net.asked), ("none", []))         # nothing is searched before the button is pressed
        s = self.do(find=self.net.address)
        self.assertEqual((s["link"], s["fw"]), ("found", "V13.6"))
        self.net.code = "123456"
        s = self.do(pair="000000")
        self.assertEqual((s["link"], s["why"]), ("found", "wrong code"))
        s = self.do(pair="123456")
        self.assertEqual((s["link"], s["why"]), ("ok", ""))
        self.assertNotIn("c3c3", json.dumps(s))

    def test_not_found(self):
        board_find.save(key="", address="")
        s = self.do(find="")
        self.assertEqual(s["link"], "none")
        self.assertIn("does not answer", s["why"])

    def test_the_board_goes_and_comes_back(self):
        self.link.step(0)
        self.assertEqual(self.link.state()["link"], "ok")
        port = self.net.server.server_port
        self.net.close()
        self.link.step(0)
        s = self.link.state()
        self.assertEqual((s["link"], bool(s["why"])), ("lost", True))
        again = NetBoard(self.files, port)
        self.addCleanup(again.close)
        again.restart()
        self.link.step(0)
        self.assertEqual(self.link.state()["link"], "ok")
        self.net = mock.Mock()

    def test_the_board_forgot_this_pc(self):
        self.net.key = "00" * 32
        self.link.step(0)
        s = self.link.state()
        self.assertEqual(s["link"], "found")
        self.assertIn("pair it again", s["why"])

    def test_the_reason_follows_the_language(self):
        self.net.key = "00" * 32
        self.link.step(0)
        i18n.set_language("ro")
        self.assertNotIn("pair it again", self.link.state()["why"])

    def test_wrong_wishes(self):
        for wrong in ({}, [], "x", {"pair": "12"}, {"pair": 123456}, {"pair": "12345a"}, {"live": "yes"}, {"send": "../x"}, {"find": "http://x"},
                      {"find": "8.8.8.8/x"}, {"nothing": True}):
            self.assertFalse(self.link.command(wrong), wrong)


class Logs(Link):
    def test_by_itself_with_the_engine_stopped(self):
        self.net.engine = "running"
        self.link.step(0)
        s = self.link.state()["logs"]
        self.assertEqual((s["new"], s["bytes"], s["copied"]), (2, 28000, 0))
        self.net.engine = "off"
        self.link.step(0)
        s = self.link.state()["logs"]
        self.assertEqual((s["new"], s["copied"], s["error"]), (0, 2, ""))
        self.assertTrue(os.path.exists(os.path.join(self.logs, "LOG", "20261216_115000.csv")))
        self.assertFalse(os.path.exists(os.path.join(self.logs, "LOG", "CAN_20261216_115000.log")))

    def test_only_when_asked(self):
        s = self.do(copy=False)
        self.assertEqual((s["logs"]["new"], s["logs"]["copied"]), (2, 0))
        s = self.do(copy_now=True)
        self.assertEqual((s["logs"]["new"], s["logs"]["copied"]), (0, 2))

    def test_an_error_is_shown_and_tried_again(self):
        self.net.card_error_after = 1
        self.link.step(0)
        s = self.link.state()
        self.assertEqual((s["link"], s["logs"]["error"]), ("ok", "the card could not be read"))
        self.net.card_error_after = None
        self.link.step(0)
        self.assertEqual(self.link.state()["logs"]["copied"], 0)            # not at once
        with mock.patch.object(board_logs, "AGAIN_S", 0):
            self.link.step(0)
        s = self.link.state()["logs"]
        self.assertEqual((s["copied"], s["error"]), (2, ""))

    def test_a_wish_comes_before_a_long_copy(self):
        self.net.block = 64
        board_find.save(copy=False)
        self.link.step(0)
        self.link.command({"copy_now": True})
        self.link.command({"live": True})
        self.link.step(0)
        self.assertLess(self.link.state()["logs"]["copied"], 2)
        self.link.step(0)
        self.link.step(0)
        self.assertTrue(board_find.load()["live"])


class Versions(Link):
    def setUp(self):
        super().setUp()
        self.write(image("V13.7"), "firmware/a.bin")
        self.write(image("V13.5"), "firmware/b.bin")
        self.write(b"x", "firmware/c.bin")
        board_find.save(copy=False)
        self.link.step(0)

    def test_what_can_be_sent(self):
        self.link.step(0)
        s = self.link.state()["version"]
        self.assertEqual([x[:1] + x[2:] for x in s["files"]], [["V13.7", True], ["V13.5", False]])
        self.assertEqual(s["bad"], [["c.bin", "not a program"]])

    def test_sending(self):
        self.press()
        s = self.do(send="V13.7")
        self.assertEqual((s["version"]["step"], s["version"]["error"], s["fw"]), ("done", "", "V13.7"))
        self.assertEqual(s["version"]["before"], "V13.6")

    def test_given_up(self):
        self.assertTrue(self.link.command({"send": "V13.7"}))
        t = threading.Thread(target=self.link.step, args=(0,))
        t.start()
        end = time.monotonic() + 60
        while self.net.update["state"] != "offered" and time.monotonic() < end:
            time.sleep(0.01)
        self.link.command({"cancel": True})
        t.join(5)
        s = self.link.state()["version"]
        self.assertEqual((s["error"], self.net.update["state"], self.net.received), ("given up", "none", b""))

    def test_refused_on_the_board(self):
        self.press("refused")
        s = self.do(send="V13.7")
        self.assertEqual((s["version"]["error"], s["link"]), ("refused on the board", "ok"))


class Panel(Link):
    def test_the_page_asks_and_wishes(self):
        server, port = panel.start_server(mock.Mock(), 18733, self.link)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)

        def ask(body=None, **headers):
            r = urllib.request.Request("http://127.0.0.1:%d/board" % port, body, {k.replace("_", "-"): v for k, v in headers.items()})
            try:
                with urllib.request.urlopen(r, timeout=5) as x:
                    return x.status, x.read()
            except urllib.error.HTTPError as e:
                with e:
                    return e.code, b""
        self.assertEqual(json.loads(ask()[1])["link"], "none")
        self.assertEqual(ask(b'{"live": false}')[0], 403)
        self.assertEqual(ask(b'{"live": false}', X_Panel="1")[0], 200)
        self.assertEqual(ask(b'{"live": 3}', X_Panel="1")[0], 409)
        self.assertEqual(ask(b'{', X_Panel="1")[0], 409)
        self.assertFalse(board_find.load()["live"])


if __name__ == "__main__":
    unittest.main()
