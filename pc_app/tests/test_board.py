"""The board over Wi-Fi: pairing, signatures, files, live, a new version. With a fake board in this PC.

  python tests\\test_board.py
"""
import contextlib
import io
import json
import os
import re
import threading
import time
import unittest
from unittest import mock

from fake_board import ROOT, Base
from fake_board import Board as Records
from fake_net_board import PAIRED, NetBoard, free_port, image

import board
import board_api
import board_find
import board_logs
import board_update
import can_format
import capture
import i18n
import network_port
import serial_port
from board_api import Board, BoardError
from recorder import Recorder


class Net(Base):
    files = {}

    def setUp(self):
        super().setUp()
        patch = mock.patch.object(board_find, "SETTINGS", os.path.join(self.d, "board.json"))
        patch.start()
        self.addCleanup(patch.stop)
        self.net = NetBoard(self.files)
        self.addCleanup(self.net.close)
        board_find.save(address=self.net.address, key=PAIRED)
        self.board = Board(self.net.address, PAIRED, 2)

    def refused(self, word, do, *a):
        with self.assertRaises(BoardError) as e:
            do(*a)
        self.assertEqual(e.exception.word, word)

    def press(self, state="accepted"):
        """What the user does on the screen of the board, when it asks."""
        def wait():
            while self.net.update["state"] != "offered":
                time.sleep(0.01)
            self.net.update["state"] = state
        threading.Thread(target=wait, daemon=True).start()


class Requests(Net):
    def test_the_signature_of_the_document(self):
        """The worked example; the firmware checks the same one (tests/test_access.cpp)."""
        for name in ("NETWORK_EN.md", "RETEA.md"):
            with open(os.path.join(ROOT, "docs", name), encoding="utf-8") as f:
                x = dict(re.findall(r"^    (\w+) +(\S.*)$", f.read(), re.M))
            self.assertEqual(board_api.sign(x["key"], x["method"], x["path"], x["boot"], int(x["count"]), x["digest"]), x["signature"])

    def test_the_count_grows(self):
        self.assertEqual(self.board.status()["engine"], "off")
        first = self.net.last
        self.board.status()
        self.assertGreater(self.net.last, first)

    def test_another_program_was_faster(self):
        self.net.last = int(time.time() * 1000) + 5000
        self.assertEqual(self.board.status()["fw"], "V13.6")

    def test_two_threads_of_this_program_wait_in_line(self):
        """Otherwise one that asks all the time can overtake the other for ever."""
        stop, other = threading.Event(), Board(self.net.address, PAIRED, 2)

        def busy():
            while not stop.is_set():
                other.status()
        t = threading.Thread(target=busy)
        t.start()
        try:
            with mock.patch.object(board_api, "ATTEMPTS", 1):
                for _ in range(40):
                    self.board.status()
        finally:
            stop.set()
            t.join()

    def test_after_a_restart_of_the_board(self):
        self.board.status()
        self.net.restart()
        self.assertEqual(self.board.status()["fw"], "V13.6")

    def test_a_wrong_key(self):
        self.refused("key", Board(self.net.address, "00" * 32, 2).status)
        self.refused("key", Board(self.net.address, None, 2).status)

    def test_nobody_there(self):
        self.refused("gone", Board("127.0.0.1:%d" % free_port(), PAIRED, 0.5).status)

    def test_addresses(self):
        for bad in ("", "a b", "x/y", "http://x", "1.2.3.4:99999999", "-x", "x\r\nHost: y", "[::1]"):
            with self.assertRaises(ValueError, msg=bad):
                Board(bad)
            self.assertFalse(board_find.is_local(bad))
        self.assertTrue(board_find.is_local("127.0.0.1:80"))
        self.assertTrue(board_find.is_local("192.168.1.20"))
        self.assertFalse(board_find.is_local("8.8.8.8"))


class Pairing(Net):
    def test_the_code(self):
        board_find.forget()
        self.refused("closed", self.board.pair, "123456")
        self.net.code = "123456"
        self.refused("code", self.board.pair, "000000")
        board_find.pair(self.board, "123456")
        self.assertEqual(board_find.load()["key"], "c3" * 32)
        self.assertEqual(board_find.find().status()["fw"], "V13.6")

    def test_five_tries(self):
        self.net.code = "123456"
        for _ in range(5):
            self.refused("code", self.board.pair, "000000")
        self.refused("closed", self.board.pair, "123456")

    def test_the_choice_of_language_keeps_the_key(self):
        with mock.patch.object(i18n, "SETTINGS", os.path.join(self.d, "settings.json")):
            i18n.save_language("ro")
        self.assertEqual(board_find.load()["key"], PAIRED)

    def test_a_broken_settings_file(self):
        for content in (b"", b"{", b"[]", b'{"key": 3, "live": "x"}'):
            self.write(content, "board.json")
            self.assertEqual(board_find.load(), board_find.START)


class Files(Net):
    files = {"LOG/20261216_115000.csv": os.urandom(30001), "LOG/20261216_115000_EV.csv": b"x;y\n" * 9, "SHOT/DPF_1.bmp": os.urandom(8192),
             "LOG/CAN_20261216_115000.log": os.urandom(5000), "LOG/20261216_190000.csv": b"now"}

    def setUp(self):
        super().setUp()
        self.net.busy.add("LOG/20261216_190000.csv")
        self.logs = os.path.join(self.d, "logs")

    def copied(self):
        return sorted(os.path.relpath(os.path.join(where, n), self.logs).replace(os.sep, "/") for where, _, names in os.walk(self.logs) for n in names)

    def whole(self, name):
        with open(os.path.join(self.logs, name), "rb") as f:
            return f.read() == self.files[name]

    def test_only_what_is_new_and_closed(self):
        self.assertEqual(len(board_logs.copy_new(self.board, self.logs)), 3)
        self.assertEqual(self.copied(), ["LOG/20261216_115000.csv", "LOG/20261216_115000_EV.csv", "SHOT/DPF_1.bmp"])
        self.assertTrue(all(self.whole(n) for n in self.copied()))
        self.assertEqual(board_logs.copy_new(self.board, self.logs), [])
        self.assertEqual(len(board_logs.copy_new(self.board, self.logs, ("capture",))), 1)
        self.assertEqual(len(self.net.files), 5)        # nothing was deleted on the board

    def test_broken_in_the_middle(self):
        file = next(f for f in self.board.files() if f["bytes"] == 30001)
        for defect, word in ((dict(cut_after=3), "gone"), (dict(card_error_after=2), "card"), (dict(damage=True), "gone")):
            with self.subTest(defect=defect):
                for name, value in defect.items():
                    setattr(self.net, name, value)
                self.refused(word, board_logs.copy_file, self.board, file, self.logs)
                self.assertEqual([n for n in self.copied() if not n.endswith(".part")], [])
                self.assertEqual(self.net.copied, {})
                self.net.cut_after = self.net.card_error_after = None
        done = []
        board_logs.copy_file(self.board, file, self.logs, done.append)
        self.assertGreater(done[0], 4096)               # it went on, it did not start again
        self.assertTrue(self.whole("LOG/20261216_115000.csv"))
        self.assertEqual(self.copied(), ["LOG/20261216_115000.csv"])

    def test_two_programs_at_once(self):
        file = next(f for f in self.board.files() if f["bytes"] == 30001)
        second = []

        def also(done):
            if not second:
                try:
                    second.append(board_logs.copy_file(self.board, file, self.logs))
                except OSError as e:
                    second.append(e)
        board_logs.copy_file(self.board, file, self.logs, also)
        self.assertIsInstance(second[0], OSError)
        self.assertTrue(self.whole("LOG/20261216_115000.csv"))

    def test_the_engine_runs(self):
        self.net.engine = "running"
        self.refused("engine", board_logs.copy_new, self.board, self.logs)

    def test_the_same_name_with_another_content(self):
        board_logs.copy_new(self.board, self.logs)
        self.net.files = {"LOG/20261216_115000.csv": b"a new card"}
        path, = board_logs.copy_new(self.board, self.logs)
        self.assertEqual(os.path.basename(path), "20261216_115000_2.csv")
        self.assertTrue(self.whole("LOG/20261216_115000.csv"))
        self.net.copied = {}                            # the list on the card was lost
        board_logs.copy_new(self.board, self.logs)
        self.assertEqual(len([n for n in self.copied() if n.startswith("LOG/20261216_115000")]), 3)

    def test_names_from_the_board_stay_in_the_folder(self):
        for name in ("LOG/../x.csv", "../x", "LOG/a/b", "C:/x", "LOG/", "LOG/.x", "LOG\\x.csv", "LOG/x:y"):
            self.assertEqual(board_logs.wanted([{"name": name, "kind": "log", "bytes": 1, "copied": False, "busy": False}]), [], name)


class Live(Net):
    def record(self, records, seconds=0.6):
        self.net.records, self.net.live_s = records, 2
        recorder = Recorder(network_port.NetworkPort, os.path.join(self.d, "capture_1.log"), "WIFI", 0.05)
        recorder.start()
        time.sleep(seconds)
        recorder.stop.set()
        recorder.join(5)
        recorder.f.close()
        return recorder.c

    def test_the_same_records_as_on_the_cable(self):
        b = Records()
        for _ in range(300):
            b.ask("22F40C")
            b.answer("62F40C0C0A")
        c = self.record(b)
        self.assertEqual((c.bad, c.lost, c.frames), (0, 0, 600))
        with open(os.path.join(self.d, "capture_1.log"), "rb") as f:
            ours = [line for line in f if not line.startswith(b"#PC,")]
        self.assertEqual(b"".join(ours), b"".join(b.b))

    def test_turned_off_in_the_page(self):
        board_find.save(live=False)
        with self.assertRaises(serial_port.PortLost):
            network_port.NetworkPort()
        self.assertEqual(self.net.asked, [])
        board_find.save(live=True)
        with mock.patch.object(network_port.NetworkPort, "CHECK_S", 0):
            port = network_port.NetworkPort()
            port.read()
            board_find.save(live=False)
            with self.assertRaises(serial_port.PortLost):
                port.read()
            port.close()

    def test_the_cable_first(self):
        with mock.patch.object(network_port, "list_ports", lambda: ["COM3"]), mock.patch.object(network_port, "WindowsPort") as cable:
            network_port.open_any("COM3")
            cable.assert_called_once_with("COM3")
        with mock.patch.object(network_port, "list_ports", lambda: ["COM9"]):
            port = network_port.open_any("COM3")
            self.assertIsInstance(port, network_port.NetworkPort)
            port.close()

    def test_the_names_of_the_port(self):
        self.assertEqual(capture.arguments([]).port, "AUTO")
        self.assertEqual(capture.arguments(["--port", "wifi"]).port, "WIFI")
        self.assertEqual(capture.arguments(["--port", "com5"]).port, "COM5")
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            capture.arguments(["--port", "x"])


class Repeats(Base):
    """Frames that the board grouped because the way was too slow are not lost frames."""

    def capture(self):
        b = Records()
        b.ask("22F40C")
        first = b.seq
        b.seq += 49
        b._put(can_format.marker_line(b.seq, int(b.t * 1e6) + 9, "REPEAT", **{"n": 50, "from": first}))
        b.ask("22F40C")
        b.sync()
        return b

    def test_in_the_recorder(self):
        recorder = Recorder(lambda: None, os.path.join(self.d, "c.log"))
        recorder._count(b"".join(self.capture().b))
        recorder.f.close()
        self.assertEqual((recorder.c.bad, recorder.c.lost, recorder.c.frames), (0, 0, 52))

    def test_in_the_report(self):
        from capture_file import read_capture
        r = read_capture(self.write(self.capture().b))
        self.assertEqual((r.lost, r.kinds["F"]), (0, 52))

    def test_in_the_page(self):
        import live
        m = live.Model()
        for line in self.capture().b:
            m.line(line.rstrip(b"\n"))
        self.assertEqual(m.lost, 0)

    def test_a_real_loss_before_it_is_seen(self):
        b = Records()
        b.ask("22F40C")
        b.seq += 59
        b._put(can_format.marker_line(b.seq, int(b.t * 1e6) + 9, "REPEAT", **{"n": 50, "from": b.seq - 49}))
        recorder = Recorder(lambda: None, os.path.join(self.d, "c.log"))
        recorder._count(b"".join(b.b))
        recorder.f.close()
        self.assertEqual(recorder.c.lost, 10)


class NewVersion(Net):
    def setUp(self):
        super().setUp()
        self.image = board_update.Image(self.write(image(), "V13.7.bin"))

    def run_update(self):
        steps = []
        u = board_update.Update(self.board, self.image, lambda u: steps.append(u.step), lambda s: time.sleep(0.02))
        u.run()
        return u, list(dict.fromkeys(steps))

    def test_the_file(self):
        self.assertEqual((self.image.version, self.image.board), ("V13.7", "ws-s3-lcd-5b"))
        good = image()
        for what, data in (("damaged", good[:500] + b"?" + good[501:]), ("cut", good[:5000]), ("damaged", good[:-1]), ("damaged", good + b"x"),
                           ("not a program", b"MZ" + bytes(200)), ("not a program", b""), ("for another chip", image(chip=0)),
                           ("too large", good + bytes(0x300000))):
            with self.assertRaises(board_update.BadImage) as e:
                board_update.Image(self.write(data, "x.bin"))
            self.assertEqual(str(e.exception), what)

    def test_order_of_versions(self):
        order = ["V13.6-t1", "V13.6-t2", "V13.6-t10", "V13.6", "V13.7", "V13.10", "V14.0"]
        for a, b in zip(order, order[1:]):
            self.assertTrue(board_update.newer(b, a), (a, b))
            self.assertFalse(board_update.newer(a, b))
        self.write(image("V13.10"), "a.bin")
        self.write(b"bad", "b.bin")
        good, bad = board_update.versions(self.d)
        self.assertEqual([x.version for x in good], ["V13.10", "V13.7"])
        self.assertEqual(bad, [("b.bin", "not a program")])

    def test_everything_goes_well(self):
        self.press()
        u, steps = self.run_update()
        self.assertEqual(steps, ["confirm", "send", "write", "restart", "trial", "done"])
        self.assertEqual((self.net.received, self.net.fw, u.sent), (self.image.data, "V13.7", self.image.size))

    def test_nothing_goes_before_the_user_agrees(self):
        self.board.ask("POST", "/v1/update", board_update.Update(self.board, self.image).offer())
        self.refused("confirm", self.board.send, "/v1/update", self.image.pieces, self.image.size, self.image.sha256)
        self.assertEqual(self.net.received, b"")

    def test_the_user_says_no(self):
        self.press("refused")
        self.refused("refused", self.run_update)
        self.assertEqual(self.net.received, b"")

    def test_for_another_board(self):
        self.image = board_update.Image(self.write(image(board="other"), "o.bin"))
        self.refused("board", self.run_update)

    def test_the_engine_runs(self):
        self.net.engine = "running"
        self.refused("engine", self.run_update)

    def test_the_new_version_does_not_start(self):
        self.net.new_version_works = False
        self.press()
        self.refused("went_back", self.run_update)

    def test_the_board_does_not_come_back(self):
        self.net.comes_back = False
        self.board.timeout = 0.2
        self.press()
        with mock.patch.object(board_update, "RESTART_S", 1):
            self.refused("not_back", self.run_update)

    def test_the_answer_is_lost_but_the_new_version_starts(self):
        self.net.answer_lost = True             # the radio was away while the flash was written
        self.press()
        self.assertEqual(self.run_update()[1], ["confirm", "send", "write", "restart", "trial", "done"])
        self.assertEqual(self.net.fw, "V13.7")

    def test_the_answer_is_lost_and_the_writing_failed(self):
        self.net.answer_lost = self.net.write_fails = True
        self.press()
        self.refused("damaged", self.run_update)

    def test_given_up_on_the_pc(self):
        u = board_update.Update(self.board, self.image, sleep=lambda s: None)
        u.cancelled = True
        self.refused("cancelled", u.run)
        self.assertEqual(self.net.update["state"], "none")


class CommandLine(Net):
    files = {"LOG/20261216_115000.csv": b"1;2\n" * 100}

    def run_board(self, *a):
        out = io.StringIO()
        with contextlib.redirect_stdout(out), mock.patch.object(i18n, "prepare_output"), \
                mock.patch.object(board, "LOGS_DIR", os.path.join(self.d, "logs")), mock.patch.object(board, "FIRMWARE_DIR", self.d), \
                mock.patch.object(board_update, "ASK_S", 0.02):
            code = board.main([*a, "--lang", "en"])
        return code, out.getvalue()

    def test_status_and_logs(self):
        code, text = self.run_board("status", "--json")
        self.assertEqual((code, json.loads(text)["fw"]), (0, "V13.6"))
        self.assertNotIn(PAIRED, text)
        self.assertIn("V13.6", self.run_board("status")[1])
        code, text = self.run_board("logs", "--json")
        self.assertEqual((code, len(json.loads(text)["copied"])), (0, 1))
        self.assertEqual(json.loads(self.run_board("logs", "--json")[1])["copied"], [])

    def test_send(self):
        self.write(image(), "x.bin")
        self.press()
        code, text = self.run_board("send", "V13.7", "--json")
        self.assertEqual((code, json.loads(text.splitlines()[-1])["step"], self.net.fw), (0, "done", "V13.7"))
        self.assertEqual(self.run_board("send", "V13.9")[0], board.FAILED)

    def test_each_failure_has_its_code(self):
        self.net.engine = "running"
        self.assertEqual(self.run_board("logs")[0], board.REFUSED)
        board_find.save(key="")
        self.assertEqual(self.run_board("status")[0], board.NOT_PAIRED)
        nobody = "127.0.0.1:%d" % free_port()
        board_find.save(address=nobody, key=PAIRED)
        with mock.patch.object(board_find, "DEFAULT", nobody):
            self.assertEqual(self.run_board("status")[0], board.NOT_FOUND)

    def test_pair(self):
        board_find.save(key="")
        self.net.code = "654321"
        code, text = self.run_board("pair", "654321")
        self.assertEqual((code, board_find.load()["key"]), (0, "c3" * 32))
        self.assertNotIn("c3c3", text)


if __name__ == "__main__":
    unittest.main()
