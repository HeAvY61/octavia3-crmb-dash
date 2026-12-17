"""The live page: the capture being written now, or an old one played again.

  python panel.py                 follows the newest capture and opens the window
  python panel.py --file x.log    a certain capture
  python panel.py --play          plays the newest capture with data from the car, as if it were happening now
  python panel.py --play x.log    plays this one
  python panel.py --port 8714     another address
  python panel.py --text          only the events, in this window

Only the page stays on the screen; closing it stops the program too. With --console the black window stays.

It reads the capture file; it does not open the board's port, so it cannot stop the capture. With
the board it talks only over Wi-Fi (board_link.py), for the tab "Board"; over the cable the capture
copies the logs and tells it how far it is. The page is seen only from this computer (127.0.0.1) and needs no Internet. The notes written in the
page go to <capture>_note.csv, from where the report takes them.
"""
import argparse
import json
import os
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs

import i18n
import web_files
import window
from app_info import CAPTURES_DIR, WEB_DIR
from board_link import BoardLink
from follower import Follower, newest_capture
from i18n import tr
from live_page import News
from page_state import clock
from playback import Player

SECURITY = "default-src 'none'; img-src data:; style-src 'self'; script-src 'self'; connect-src 'self'"
MINUTES_MAX = 240


def handler(player, port, link, news, tab):
    """The answers for one player and one board on one port."""
    files = web_files.list_files(WEB_DIR)
    hosts = ("127.0.0.1:%d" % port, "localhost:%d" % port)

    class Request(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"       # a few connections for the whole page, not a new one for every file
        disable_nagle_algorithm = True

        def log_message(self, *a):
            pass

        def answer(self, code, kind, body):
            self.send_response(code)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Security-Policy", SECURITY)
            self.send_header("X-Content-Type-Options", "nosniff")
            self.end_headers()
            self.wfile.write(body)

        def text(self, code, text):
            self.answer(code, "text/plain", text.encode())

        def from_here(self):
            # Another host = another site that tries to read through the browser.
            if self.headers.get("Host") in hosts:
                return True
            self.text(403, "only from this computer")
            return False

        def keep_open(self):
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.send_header("Connection", "close")
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            tab.hold(self.connection)
            self.close_connection = True

        def do_GET(self):
            if not self.from_here():
                return
            address, _, query = self.path.partition("?")
            if address in files:
                path, kind = files[address]
                with open(path, "rb") as f:
                    return self.answer(200, kind, f.read())
            if address == "/alive" and tab:
                return self.keep_open()
            if address == "/state":
                if tab:
                    tab.asked()
                try:
                    minutes = float(parse_qs(query).get("minutes", ["10"])[0])
                    state = player.state(min(MINUTES_MAX, max(1, minutes)))
                    if news:
                        state["capture"] = news.state()
                    state = json.dumps(state, allow_nan=False)
                except ValueError:
                    return self.text(400, "bad request")
                return self.answer(200, "application/json", state.encode())
            if address == "/board" and link:
                return self.answer(200, "application/json", json.dumps(link.state()).encode())
            if address == "/captures":
                return self.answer(200, "application/json", json.dumps(player.captures()).encode())
            self.text(404, "not found")

        def do_POST(self):
            keep, self.close_connection = self.close_connection, True       # a refused body is not read: nothing may follow it
            if not self.from_here():
                return
            length = self.headers.get("Content-Length", "")
            # Our own header: a foreign page cannot send it without permission.
            if self.headers.get("X-Panel") != "1" or not length.isdigit() or int(length) > 2000:
                return self.text(403, "no")
            body = self.rfile.read(int(length)).decode("utf-8", "replace")
            self.close_connection = keep
            if self.path == "/note":
                saved = player.write_note(body)
                return self.text(200 if saved else 409, "ok" if saved else "no capture")
            if self.path == "/playback" or self.path == "/board" and link:
                try:
                    done = (player if self.path == "/playback" else link).command(json.loads(body))
                except ValueError:
                    done = False
                return self.text(200 if done else 409, "ok" if done else "no")
            if self.path == "/language" and body in i18n.LANGUAGES:
                i18n.save_language(body)
                return self.text(200, "ok")
            self.text(403, "no")

    return Request


class Server(ThreadingHTTPServer):
    allow_reuse_address = False     # otherwise, on Windows, two panels would share the same port
    daemon_threads = True
    request_queue_size = 64         # with the usual 5, a PC that stops for 2 s refuses a file and the page stays empty


def start_server(player, port, link=None, news=None, tab=None):
    """The server, on the first free port from the one asked for."""
    for p in range(port, port + 10):
        try:
            return Server(("127.0.0.1", p), handler(player, p, link, news, tab)), p
        except OSError:
            continue
    raise OSError("no free port between %d and %d" % (port, port + 9))


def print_events(follower):
    model, n = None, 0
    while True:
        read = follower.step()
        if follower.model is not model:
            model, n = follower.model, 0
            print(tr("capture: {file}", file=os.path.basename(follower.path or "") or tr("none yet")))
        for t, kind, text in model.events[n:]:
            print(clock(t), kind.upper(), text)
        n = len(model.events)
        if not read:
            time.sleep(0.3)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--file", "--fisier")
    ap.add_argument("--folder", "--dosar", default=CAPTURES_DIR)
    ap.add_argument("--play", nargs="?", const="", metavar="FILE", help="plays an old capture; without a file, the newest one with data from the car")
    ap.add_argument("--port", type=int, default=8713)
    ap.add_argument("--no-browser", "--fara-browser", action="store_true")
    ap.add_argument("--text", action="store_true", help="only the events, without the page")
    ap.add_argument("--console", "--consola", action="store_true", help="the black window stays")
    ap.add_argument("--from-capture", action="store_true", help=argparse.SUPPRESS)      # started by capture.py, which tells what happens
    ap.add_argument(window.HIDDEN, action="store_true", help=argparse.SUPPRESS)
    i18n.add_argument(ap)
    a = ap.parse_args(argv)
    i18n.prepare_output()
    i18n.choose(a.lang)
    only_page = not (a.console or a.text or a.no_browser or a.from_capture)
    if only_page and not a.hidden:
        window.start_hidden(__file__, sys.argv[1:] if argv is None else argv)
        return 0
    follower = Follower(a.folder, a.file)
    if a.text:
        print_events(follower)
    follower.start()
    player = Player(follower)
    if a.play is not None:
        path = a.play or player.newest_with_car() or newest_capture(a.folder)
        if not path or not player.open(path):
            window.say(tr("There is nothing to play in {file}", file=path or a.folder), a.hidden)
            if a.hidden:
                return 1
    news = News(sys.stdin.fileno()) if a.from_capture else None
    link = BoardLink(capture=news)
    if news:
        news.start()
    server, port = start_server(player, a.port, link, news, tab := window.Tab())
    link.start()
    address = "http://127.0.0.1:%d/" % port
    print(tr("The live page: {address}", address=address))
    if a.no_browser:
        server.serve_forever()
    threading.Thread(target=server.serve_forever, daemon=True).start()
    window.open_window(address, "Octavia3_PC_%d" % port, tab).wait_closed()
    return 0


if __name__ == "__main__":
    sys.exit(window.run(main))
