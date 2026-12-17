"""The live page: opens it in any browser, knows when it was closed, hides the black window.

Any browser of the Chromium family can show a page without tabs and with a profile of its own. Edge
comes with Windows, so it is the first; the others are for computers without it. When there is none,
the page opens as a tab of the default browser (Firefox, for example), and a connection kept open
tells when it is closed.
"""
import ctypes
import os
import subprocess
import sys
import tempfile
import threading
import time
import webbrowser

from i18n import tr

BROWSERS = (r"Microsoft\Edge\Application\msedge.exe", r"Google\Chrome\Application\chrome.exe",
            r"BraveSoftware\Brave-Browser\Application\brave.exe", r"Vivaldi\Application\vivaldi.exe", r"Chromium\Application\chrome.exe")
PLACES = ("ProgramFiles(x86)", "ProgramFiles", "ProgramW6432", "LOCALAPPDATA")
OFFERS = "Translate,msEdgeTranslate"                    # what the browser offers by itself over the page
HIDDEN = "--hidden"             # added to the command of a program that runs without the black window


def find_browsers():
    """The installed ones that can open the page in its own window, the preferred one first."""
    paths = [os.path.join(os.environ[place], browser) for browser in BROWSERS for place in PLACES if os.environ.get(place)]
    return [path for path in dict.fromkeys(paths) if os.path.exists(path)]


class Window:
    """A browser with its own profile: the process lives exactly as long as the window."""

    def __init__(self, browser, url, name):
        # Every browser has its own folder: they do not understand each other's.
        self.profile = os.path.join(tempfile.gettempdir(), name, os.path.splitext(os.path.basename(browser))[0])
        self.process = subprocess.Popen(
            [browser, "--app=" + url, "--start-maximized", "--user-data-dir=" + self.profile, "--no-first-run", "--no-default-browser-check",
             "--disable-features=" + OFFERS],
            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def wait_closed(self):
        self.process.wait()
        # A window left from before takes the new page over and the new process ends at once.
        # The browser keeps this file as long as any window of the profile is open.
        while os.path.exists(os.path.join(self.profile, "lockfile")):
            time.sleep(0.3)


class Tab:
    """The page in a browser we know nothing about: it keeps a connection open, which breaks when the
    page is closed, or the whole browser, in any way."""
    RELOAD_S = 5                # a page that was only loaded again is back by then
    FIRST_S = 60                # for the browser to open

    def __init__(self):
        self.lock = threading.Lock()
        self.connections, self.came, self.seen = 0, False, time.monotonic()

    def asked(self):
        self.seen = time.monotonic()

    def hold(self, connection):
        """Returns when the page at the other end is gone."""
        with self.lock:
            self.connections, self.came = self.connections + 1, True
        try:
            while connection.recv(1024):
                pass
        except OSError:
            pass
        with self.lock:
            self.connections, self.seen = self.connections - 1, time.monotonic()

    @property
    def closed(self):
        return not self.connections and time.monotonic() - self.seen > (self.RELOAD_S if self.came else self.FIRST_S)

    def wait_closed(self):
        while not self.closed:
            time.sleep(0.3)
        if not self.came:
            raise RuntimeError(tr("no browser opened the page; try PORNESTE.bat --console"))


def open_window(url, name, tab):
    """The Window, or the tab when the page was opened in the default browser."""
    for browser in find_browsers():
        try:
            return Window(browser, url, name)
        except OSError:
            pass                        # blocked or broken: the next one
    webbrowser.open(url)
    return tab


# ------------------------------------------------------- without the black window

def start_hidden(script, argv):
    """Starts the program again without the black window, which can then close."""
    subprocess.Popen([sys.executable, "-B", os.path.abspath(script), *argv, HIDDEN], stdin=subprocess.DEVNULL,
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)


def say(text, hidden):
    """What must be seen even when there is no black window."""
    print(text)
    if hidden:
        ctypes.windll.user32.MessageBoxW(None, text, "Octavia3 PC", 0x10030)      # warning, in front


def run(main):
    """Runs main(); a hidden program tells its error in a small window instead of ending in silence."""
    try:
        return main()
    except KeyboardInterrupt:
        return 0
    except Exception as e:
        if HIDDEN in sys.argv:
            say(tr("Octavia3 PC stopped: {why}", why="%s: %s" % (type(e).__name__, e)), True)
        raise
