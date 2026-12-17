"""The window of the page: when it counts as closed, and the programs without the black window. No browser is opened.

  python tests\\test_window.py
"""
import contextlib
import io
import json
import os
import subprocess
import sys
import threading
import time
import unittest
import urllib.request
from unittest import mock

from fake_board import APP, Base

import i18n
import live_page
import panel
import window


class Closing(Base):
    def edge(self):
        """A program that ends at once, as Edge does when a window left from before takes the page over."""
        return self.write(b"@exit /b 0\r\n", "edge.cmd")

    def test_closed_means_the_last_window_of_the_profile(self):
        with mock.patch.object(window.tempfile, "gettempdir", return_value=self.d):
            w = window.Window(self.edge(), "http://127.0.0.1:1/", "profile")
        self.assertIn("--user-data-dir=" + os.path.join(self.d, "profile", "edge"), w.process.args)
        os.makedirs(w.profile)
        lock = self.write(b"", os.path.join("profile", "edge", "lockfile"))
        waits = threading.Thread(target=w.wait_closed, daemon=True)
        waits.start()
        waits.join(1.5)
        self.assertTrue(waits.is_alive())
        os.remove(lock)
        waits.join(5)
        self.assertFalse(waits.is_alive())

    def test_edge_in_its_own_window(self):
        with mock.patch.object(window, "find_browsers", return_value=["edge.exe"]), mock.patch.object(window.subprocess, "Popen") as run:
            self.assertIsInstance(window.open_window("http://127.0.0.1:1/", "p", None), window.Window)
        self.assertEqual(run.call_args[0][0][:2], ["edge.exe", "--app=http://127.0.0.1:1/"])

    def test_default_browser_when_none_of_them_starts(self):
        with mock.patch.object(window, "find_browsers", return_value=["edge.exe"]), mock.patch.object(window.webbrowser, "open") as browser, \
                mock.patch.object(window.subprocess, "Popen", side_effect=OSError("blocked")):
            self.assertEqual(window.open_window("http://127.0.0.1:1/", "p", "tab"), "tab")
            browser.assert_called_once_with("http://127.0.0.1:1/")

    def test_other_browsers(self):
        here = {place: "" for place in window.PLACES}
        here["LOCALAPPDATA"], here["ProgramFiles"] = self.d, os.path.join(self.d, "programs")
        with mock.patch.dict(window.os.environ, here):
            self.assertEqual(window.find_browsers(), [])
            chrome, brave = (os.path.join(self.d, x) for x in (window.BROWSERS[1], window.BROWSERS[2]))
            for path in (brave, chrome):
                os.makedirs(os.path.dirname(path))
                open(path, "wb").close()
            self.assertEqual(window.find_browsers(), [chrome, brave])
            with mock.patch.object(window.subprocess, "Popen", side_effect=[OSError("blocked"), mock.Mock()]) as run:
                self.assertTrue(window.open_window("http://127.0.0.1:1/", "p", None).profile.endswith("brave"))     # the next one
            self.assertEqual([x[0][0][0] for x in run.call_args_list], [chrome, brave])

    def test_a_tab_of_any_browser(self):
        now = [0.0]
        with mock.patch.object(window.time, "monotonic", side_effect=lambda: now[0]):
            def after(seconds):
                now[0] += seconds
                return tab.closed
            tab = window.Tab()
            self.assertFalse(after(50))             # the browser still opens
            page = mock.Mock()
            page.recv.side_effect = lambda n: self.assertFalse(after(9999)) or b""      # in the background nothing is asked
            tab.hold(page)
            self.assertFalse(after(2))
            page.recv.side_effect = lambda n: self.assertFalse(after(30)) or b""
            tab.hold(page)                          # it was only loaded again
            tab.asked()
            self.assertFalse(after(4))
            page.recv.side_effect = ConnectionResetError
            tab.hold(page)
            self.assertTrue(after(6))
            tab = window.Tab()
            self.assertTrue(after(61))
            with self.assertRaises(RuntimeError):   # it never opened: this is said, not passed over in silence
                tab.wait_closed()

    def test_the_program_ends_when_the_connection_of_the_page_breaks(self):
        def browser(url):
            page = urllib.request.urlopen(url + "alive", timeout=5)
            threading.Timer(1, page.close).start()
        with mock.patch.object(window, "find_browsers", return_value=[]), mock.patch.object(window.webbrowser, "open", side_effect=browser), \
                mock.patch.object(window.Tab, "RELOAD_S", 0.5), mock.patch.object(panel, "BoardLink"), contextlib.redirect_stdout(io.StringIO()):
            start = time.monotonic()
            self.assertEqual(panel.main(["--hidden", "--lang", "en", "--folder", self.d, "--port", "18724"]), 0)
            self.assertGreater(time.monotonic() - start, 1.4)

    def test_an_error_without_the_black_window_is_still_seen(self):
        with mock.patch.object(window, "say") as say:
            for argv, seen in ((["x.py"], 0), (["x.py", window.HIDDEN], 1)):
                with mock.patch.object(window.sys, "argv", argv), self.assertRaises(OSError):
                    window.run(mock.Mock(side_effect=OSError("no free port")))
                self.assertEqual(say.call_count, seen)
        self.assertIn("no free port", say.call_args[0][0])

    def test_the_panel_ends_with_its_window(self):
        with mock.patch.object(panel.window, "open_window") as opened, mock.patch.object(panel, "BoardLink"), contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(panel.main(["--hidden", "--lang", "en", "--folder", self.d, "--port", "18723"]), 0)
            opened.return_value.wait_closed.assert_called_once_with()


class Telling(Base):
    def test_the_page_hears_the_capture(self):
        read, write = os.pipe()
        news = live_page.News(read)
        news.start()
        page = live_page.LivePage.__new__(live_page.LivePage)
        page.process = mock.Mock(stdin=os.fdopen(write, "wb"))
        self.assertEqual(news.state()["text"], "")
        page.tell("astept placa: ă \n x", True, {"by": "cable"})
        for _ in range(100):
            if news.last["bad"]:
                break
            time.sleep(0.02)
        self.assertEqual((news.state(), news.logs), ({"text": "astept placa: ă \n x", "bad": True}, {"by": "cable"}))
        page.tell("")
        page.process.stdin.close()
        news.join(5)
        news.source.close()
        i18n.set_language("en")
        self.assertIn("stopped", news.state()["text"])
        self.assertEqual(news.logs, {})
        page.tell("too late")                       # the page was closed meanwhile: nothing happens
        json.dumps(news.state())

    def test_the_end_is_clean_while_the_capture_is_still_there(self):
        """Any other code than 0 means a broken page, which the capture would open again."""
        code = "import sys; sys.path.insert(0, %r); import live_page; live_page.News(0).start(); sys.exit(0)" % APP
        x = subprocess.Popen([sys.executable, "-B", "-c", code], stdin=subprocess.PIPE, stderr=subprocess.PIPE)
        self.addCleanup(x.stderr.close)
        self.addCleanup(x.stdin.close)
        self.assertEqual(x.wait(20), 0, x.stderr.read() if x.poll() else "")


if __name__ == "__main__":
    unittest.main()
