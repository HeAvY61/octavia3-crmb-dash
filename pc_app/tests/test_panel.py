"""The server of the live page: it follows the file, takes the notes, keeps the language.

  python tests\\test_panel.py
"""
import contextlib
import csv
import io
import json
import os
import threading
import time
import unittest
import urllib.error
import urllib.request
from unittest import mock

from fake_board import T0, Base, Car

import analyze
import can_format as cf
import i18n
import panel
from follower import Follower
from playback import Player


class Server(Base):
    def server(self):
        f = Follower(self.d)
        self.addCleanup(lambda: f.f and f.f.close())
        while f.step():
            pass
        server, port = panel.start_server(Player(f), 18713)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        return f, "http://127.0.0.1:%d" % port

    def ask(self, address, data=None, **headers):
        r = urllib.request.Request(address, data, {k.replace("_", "-"): v for k, v in headers.items()})
        try:
            with urllib.request.urlopen(r, timeout=5) as x:
                return x.status, x.read()
        except urllib.error.HTTPError as e:
            with e:
                return e.code, b""

    def state(self, address):
        return json.loads(self.ask(address + "/state")[1])

    def test_growing_file_and_new_capture(self):
        c = Car()
        c.drive(800, 0, 1)
        whole = b"".join(c.b)
        self.write(whole[:-20], "capture_1.log")
        f, address = self.server()
        before = f.model.frames
        self.write(whole[-20:], "capture_1.log", "ab")
        f.step()
        self.assertEqual((f.model.frames, f.model.bad), (before + 1, 0))
        q = Car()
        q.say(0x41, 0x05, 0x4E)
        os.utime(self.write(q.b, "capture_2.log"), (time.time() + 5,) * 2)
        f.searched_at = -9
        f.step()
        s = self.state(address)
        self.assertEqual((s["file"], s["values"]["coolant"][0]), ("capture_2.log", 38))

    def test_without_a_capture(self):
        _, address = self.server()
        self.assertEqual(self.state(address)["file"], "")
        self.assertEqual(self.ask(address + "/note", b"x", X_Panel="1")[0], 409)

    def test_only_from_this_computer(self):
        self.write(Car().b, "capture_1.log")
        _, address = self.server()
        self.assertEqual(self.ask(address + "/")[0], 200)
        self.assertEqual(self.ask(address + "/state", Host="evil.example")[0], 403)
        for path, body in (("/note", b"x"), ("/language", b"en"), ("/playback", b'{"close": true}')):
            self.assertEqual(self.ask(address + path, body)[0], 403)
            self.assertEqual(self.ask(address + path, body, Host="evil.example", X_Panel="1")[0], 403)
        self.assertEqual(self.ask(address + "/note", b"x" * 2001, X_Panel="1")[0], 403)
        self.assertEqual(self.ask(address + "/../capture.py")[0], 404)
        for minutes in ("abc", "nan", "inf"):
            self.assertIn(self.ask(address + "/state?minutes=" + minutes)[0], (200, 400))
        self.assertEqual(os.listdir(self.d), ["capture_1.log"])

    def test_language_is_changed_and_kept(self):
        c = Car()
        c.drive(800, 0, 1)
        self.write(c.b, "capture_1.log")
        _, address = self.server()
        with mock.patch.object(i18n, "SETTINGS", os.path.join(self.d, "settings.json")):
            for code, name, event in (("ro", "Turatie", "Motorul merge"), ("en", "Engine speed", "The engine is running")):
                self.assertEqual(self.ask(address + "/language", code.encode(), X_Panel="1")[0], 200)
                s = self.state(address)
                self.assertEqual((s["language"], s["names"]["rpm"][0], s["events"][0][2]), (code, name, event))
                i18n.set_language("ro" if code == "en" else "en")
                i18n.load_language()                                  # the next start
                self.assertEqual(i18n.language(), code)
            for wrong in (b"de", b"", b"../ro"):
                self.assertEqual(self.ask(address + "/language", wrong, X_Panel="1")[0], 403)
            self.assertEqual(i18n.language(), "en")

    def test_playback(self):
        c = Car()
        c.drive(800, 0, 20)
        self.write(c.b, "capture_1.log")
        _, address = self.server()
        self.assertEqual([x[0] for x in json.loads(self.ask(address + "/captures")[1])], ["capture_1.log"])

        def wish(body):
            return self.ask(address + "/playback", body, X_Panel="1")[0]
        self.assertEqual(wish(b'{"open": "capture_1.log"}'), 200)
        self.assertEqual([wish(b'{"playing": false}'), wish(b'{"at": 10}')], [200, 200])
        p = self.state(address)["playback"]
        self.assertEqual((p["at"], p["playing"], p["speed"]), (10, False, 1))
        self.assertEqual(self.ask(address + "/note", b"x", X_Panel="1")[0], 409)
        for wrong in (b"", b"{", b"[]", b'{"at": NaN}', b'{"open": "../app/panel.py"}', b"[" * 1900):
            self.assertEqual(wish(wrong), 409, wrong[:20])
        self.assertEqual(wish(b'{"close": true}'), 200)
        self.assertIsNone(self.state(address)["playback"])

    def test_an_old_file_is_not_a_running_capture(self):
        path = self.write(Car().b, "capture_1.log")
        os.utime(path, (time.time() - 3600,) * 2)
        f, _ = self.server()
        self.assertGreater(f.age(), 3000)
        self.write(b"\n", "capture_1.log", "ab")
        f.step()
        self.assertLess(f.age(), 5)

    def test_the_note_reaches_the_report(self):
        c = Car()
        c.drive(800, 0, 1)
        path = self.write(c.b, "capture_1.log")
        f, address = self.server()
        self.assertEqual(self.ask(address + "/note", "unghi 12,1; <b>\nx".encode(), X_Panel="1")[0], 200)
        self.assertIn("Note: unghi 12,1, <b> x", [str(e[2]) for e in f.model.events])
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(analyze.main(["--lang", "en", "report", path, "--no-browser", "--output", os.path.join(self.d, "r")]), 0)
        self.assertIn("unghi 12,1, <b> x", self.read("r", "timeline.csv"))

    def test_a_bad_line_does_not_stop_the_panel(self):
        c = Car()
        c.drive(800, 0, 1)
        garbage = [b"\x00\xff\n", b"$F,1,2*0000\n", b"#PC,x\n", cf.pc_line(T0, "SYNC", "t=ZZ"), b"$", b"A" * 9000 + b"\n"]
        self.write(c.b[:10] + garbage + c.b[10:], "capture_1.log")
        f, _ = self.server()
        self.assertEqual(f.model.v("rpm"), 800)

    def test_a_note_with_quotes_does_not_spoil_the_file(self):
        self.write(Car().b, "capture_1.log")
        f, _ = self.server()
        notes = ['"unghi 5', "treapta 3"]
        for note in notes:
            self.assertTrue(f.write_note(note))
        self.assertEqual([r[1] for r in csv.reader(io.StringIO(self.read("capture_1_note.csv")), delimiter=";")], notes)


if __name__ == "__main__":
    unittest.main()
