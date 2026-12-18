"""Tests of the page: its files, its window, and that everything fits the screen without scrolling.

  python tests\\test_page.py

The fit is measured by Edge without a window, with every value present and with long texts.
No serial port is opened and nothing on the Internet is asked for.
"""
import itertools
import json
import os
import queue
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import urllib.error
import urllib.request
from types import SimpleNamespace
from unittest import mock

from fake_board import ROOT, Car, in_both_languages

import app_info
import decode
import follower
import i18n
import live
import page_state
import panel
import playback
import web_files
import window
from i18n import tr
from playback import Player

TABS = ("live", "trip", "events", "capture", "board")
# What is left for the page on 1366 x 768 and 1920 x 1080 in a browser with tabs and in its own
# window, then the smallest size promised in style.css.
SIZES = ((1366, 620), (1366, 768), (1920, 930), (1920, 1080), (2560, 1344), (1240, 590))

# The widest value each one can have.
WIDEST = {"rpm": 5500, "speed": 250, "gear": 6, "coolant": 118, "oil": 130, "volts": 14.7, "fuel_rate": 48.8, "boost": -0.65,
          "load": 100, "pedal": 100, "torque": -380, "rail": 2000, "air": 655.35, "lambda": 7.99, "outside": -40,
          "intake": 130, "intercooler": 130, "egr": 100, "soot": 88.88, "soot_m": 88.88, "ash": 100.0,
          "regen_km": 1234.5, "dpf_raw": 1000, "near_regen": 100, "egt1": 1023, "egt3": 1023, "egt4": 1023, "codes": 127,
          "throttle_c": 100, "throttle": 100, "lambda2": 7.99, "coolant_2": 118, "run_time": 65535, "km_since_clear": 65535,
          "warmups": 255, "km_with_lamp": 65535}


class Fixed:
    """Takes the place of Follower: always the same state, in the current language."""

    def __init__(self, make_state):
        self.make_state = make_state

    def state(self, *_):
        return self.make_state()

    def captures(self):
        return [("capture_20261216_1234%02d.log" % i, 123456789, i > 0) for i in range(60)]

    def command(self, wish):
        return True


def empty_state():
    return follower.Follower(tempfile.gettempdir(), "no such file").state()


def full_engine():
    """Every row of the engine's state, with long figures."""
    m = live.Model()
    m.now, m.km, m.litres, m.moving_s = 118 * 60.0, 1124.4, 170.9, 99999
    for key, v in (("soot_m", 88.88), ("soot", 88.88), ("outside", -40)):
        m.values[key] = (v, m.now)
    e = m.engine
    e.idle, e.rail_idle, e.rail_max = [(1080, 12)] * 94, [310] * 20, (1832, 4566)
    e.lambda_min, e.boost_max = 1.18, (1.92, 2086)
    e.first, e.at80, e.highest = {k: (20, 0.0) for k in ("coolant", "oil")}, {"coolant": 6720.0, "oil": 7080.0}, {"coolant": 118, "oil": 130}
    e.volts, e.volts_min = [99, 99 * 14.7], 10.1
    e.dpf, e.soot = [(a, 12.62 * a) for a in range(5, 80)], {"soot_m": (0.0, 75.64), "soot": (0.0, 77.08)}
    e.intercooler = [99, 99 * 76.0]
    return e.summary()


def full_state():
    s, now = empty_state(), 1000000.0
    waves = [[now - 600 + i, i % 60] for i in range(600)]
    texts = [tr("Another tester is asking on the bus; the board is silent while it sees it"),
             tr("The regeneration ended after {m} min {s} s, soot {before} -> {after} g", m=117, s=16, before="22.0", after="9.3"),
             tr("Note: {text}", text="x" * 200), tr("Note: {text}", text="going uphill with a trailer " * 7), tr("Engine stopped")]
    s.update(
        file="capture_20260101_100000_10.log", now=now, age=0.2, connected=True, running=True, regen=1, regen_s=35999,
        values={k: [v, 1.0] for k, v in WIDEST.items()}, charts={k: waves for k in page_state.CHARTS},
        events=[["12:%02d:%02d" % (59 - i // 60, 59 - i % 60), ("info", "good", "warn", "bad")[i % 4], texts[i % 5]]
                for i in range(300)],
        comparisons=[["12:00:%02d" % i, tr(n), 112.3, 111.8, -100.4] for i in range(5)
                     for n in ("average, l/100 km", "instant, l/100 km", "distance, km", "oil, C")],
        engine=full_engine(),
        trip={"km": 1234.56, "litres": 112.34, "moving_s": 99999}, frames=12345678, lost=123456, bad=12345,
        gears=[[i, 110.9, 12345, 112.8] for i in range(1, 7)], info={"fw": "V13.10", "mode": "LISTEN", "car": "Volkswagen Transporter, 2016, 1.6 TDI CXXB, DSG 7 DQ200", "car_name": "Volkswagen Transporter, 2016",
              "vin": "WVWZZZ7HZGH000000", "engine_code": "CXXB (1.6 TDI)", "gearbox": "DSG 7 DQ200"},
        board={"twai_lost": "123456", "sd_drop": "123456", "usb_drop": "123456"},
        refusals={tr("{service}, code {code}", service="%02X" % i, code="31"): 1234 for i in range(20)})
    return s


def board_state(**changes):
    """The tab "Board", linked, with much to show."""
    names = ["LOG/20261216_%02d5959_EV.csv" % i for i in range(40)]
    s = {"link": "ok", "why": "", "address": "octavia-dash.local", "fw": "V13.10-t12", "live": True,
         "info": {"engine": "off", "rssi": -79, "live": {"on": True, "dropped": 123456}, "car": "Volkswagen Transporter, 2016, 1.6 TDI CXXB, DSG 7 DQ200"},
         "logs": {"new": 40, "bytes": 123456789, "first": [[n, 10 ** 8] for n in names[:4]], "now": names[0], "done": 10 ** 7, "copied": 40, "by": "wifi", "waits": False,
                  "error": tr("the board is busy with something else; try again"), "by_itself": True},
         "version": {"files": [["V13.11", 1600000, True], ["V13.6", 1600000, False]], "bad": [["Dashboard_5B.ino.bin", tr("for another chip")]],
                     "before": "", "error": "", "step": "", "target": "", "sent": 0, "size": 0}}
    for name, value in changes.items():
        s[name] = {**s[name], **value} if isinstance(value, dict) else value
    return s


def first_link():
    nothing = {"new": 0, "bytes": 0, "first": [], "now": "", "copied": 0, "error": "", "by": "", "old": "V13.6"}
    return board_state(link="found", why=tr("the board speaks another version of this language; update the PC application"), logs=nothing)


def by_cable():
    """Never linked over Wi-Fi: the logs come over the cable all the same."""
    return board_state(link="none", info={"engine": None}, logs={"by": "cable"})


def sending(**more):
    return board_state(version={"before": "V13.10-t12", "target": "V13.11", "size": 1600000, "sent": 800000, "step": "confirm", **more})


class FixedLink(Fixed):
    def command(self, wish):
        return False


def played_state():
    """An old capture, long, with everything in it."""
    s = full_state()
    s.update(playback={"at": 35000.0, "length": 35999.0, "playing": True, "speed": 30, "live_regen": True, "car": True, "start": 1000000.0, "step": 60, "speeds": [188] * 601})
    return s


def old_state():
    s = full_state()
    s.update(age=99999, regen=0, regen_s=None)
    return s


# Loads the page in a frame of each size, for each tab, and writes what does not fit.
COMMON = r"""
const sleep = ms => new Promise(r => setTimeout(r, ms));
const answer = what => fetch("/result", {method: "POST", body: JSON.stringify(what)});
// By the real clock: a slow machine only takes longer.
async function until(ready) {
  for (const end = Date.now() + 60000; !ready() && Date.now() < end;) await sleep(20);
  return ready();
}
addEventListener("unhandledrejection", e => answer({error: String(e.reason?.stack ?? e.reason)}));
"""

PROBE = r"""<!doctype html><meta charset="utf-8"><body><script>
const SIZES = %(sizes)s, TABS = %(tabs)s, MAY_SHORTEN = new Set(["source", "notice"]);
// The notice is written only with the data; the list of captures and the state of the board come after it, each by itself.
const ready = f => {
  const e = id => f.contentDocument?.getElementById(id);
  return e("notice")?.textContent && e("captures").options.length && (!e("board").classList.contains("on") || e("b-link").textContent);
};
// A page that does not start says what it got, so that the cause is in the report.
async function shown(f) {
  if (await until(() => ready(f))) return;
  const w = f.contentWindow, files = w.performance.getEntriesByType("resource").map(r => `${new URL(r.name).pathname} ${r.responseStatus} ${Math.round(r.duration)} ms`);
  throw new Error(`the page ${f.src} did not start: ${w.document.readyState}, "${w.document.body?.className}", status "${w.document.getElementById("status")?.textContent}"; ${files.join(", ")}`);
}
function problems(w) {
  const d = w.document, found = [], name = e => `${e.tagName.toLowerCase()}#${e.id}.${e.className} "${e.textContent.trim().slice(0, 30)}"`;
  const root = d.scrollingElement;
  if (root.scrollWidth > w.innerWidth || root.scrollHeight > w.innerHeight) found.push(`page ${root.scrollWidth}x${root.scrollHeight}`);
  for (const e of d.body.querySelectorAll("*")) {
    const r = e.getBoundingClientRect(), s = w.getComputedStyle(e);
    if (!r.width || ["OPTION", "SCRIPT"].includes(e.tagName)) continue;
    if (r.left < -1 || r.top < -1 || r.right > w.innerWidth + 1 || r.bottom > w.innerHeight + 1) found.push("outside: " + name(e));
    if (/auto|scroll/.test(s.overflowX + s.overflowY) && e.tagName !== "INPUT") found.push("scroll bar: " + name(e));
    if (MAY_SHORTEN.has(e.id) || ["INPUT", "SELECT", "CANVAS"].includes(e.tagName) || s.display === "inline") continue;
    // 4 px: the line box of a large digit is taller than the digit.
    if (e.scrollWidth > e.clientWidth + 1 || e.scrollHeight > e.clientHeight + 4)
      found.push(`cut by ${e.scrollWidth - e.clientWidth}x${e.scrollHeight - e.clientHeight}: ${name(e)}`);
    if (e.className === "plot" && r.height < 45) found.push("chart too low: " + r.height);
  }
  return found;
}
// Both buttons, pressed in the page: what a few places show after each.
async function switchLanguage() {
  const f = document.createElement("iframe"), seen = [];
  f.style.cssText = "border:0;width:1366px;height:768px";
  f.src = "/";
  document.body.append(f);
  await shown(f);
  const d = f.contentDocument, first = d.documentElement.lang;
  for (const code of [first === "ro" ? "en" : "ro", first]) {
    d.querySelector(`#languages [data-code=${code}]`).click();
    await until(() => d.documentElement.lang === code);
    await sleep(100);
    seen.push([d.documentElement.lang, d.querySelector("#tabs button:nth-child(3)").textContent, d.querySelector("form.note button").textContent,
      d.querySelector("form.note input").placeholder, d.getElementById("status").textContent, d.querySelector("#groups h2").textContent,
      d.querySelector("#languages [aria-pressed=true]").textContent]);
  }
  f.remove();
  return {seen};
}
(async () => {
  const results = [];
  for (const [width, height] of SIZES) for (const tab of TABS) {
    const f = document.createElement("iframe");
    f.style.cssText = `border:0;width:${width}px;height:${height}px`;
    f.src = "/#" + tab;
    document.body.append(f);
    await shown(f);
    await sleep(100);
    const d = f.contentDocument;
    results.push({width, height, tab, problems: problems(f.contentWindow), missing: d.querySelectorAll("#groups .old").length,
      values: d.querySelectorAll("#groups b span").length, charts: d.querySelectorAll(".chart").length,
      latest: d.querySelectorAll("#latest li").length, page: d.getElementById("page").textContent,
      play: [d.getElementById("play-name").textContent, d.getElementById("play-time").textContent, d.getElementById("play-speed").value,
        d.getElementById("captures").options.length], moment: ["play-from", "play-moment", "play-to"].map(id => d.getElementById(id).textContent), notice: d.getElementById("notice").textContent,
      disabled: d.querySelectorAll("form.note :enabled, #compare :enabled, #reset:enabled").length,
      status: d.getElementById("status").textContent, language: d.documentElement.lang});
    if (tab === "events" && !d.getElementById("older").disabled) {
      // Forward to the end, then back: every event is on exactly one page.
      const seen = [d.getElementById("page").textContent];
      while (!d.getElementById("older").disabled && seen.length < 99) { d.getElementById("older").click(); seen.push(d.getElementById("page").textContent); }
      results.at(-1).pages = seen;
      results.at(-1).problems.push(...problems(f.contentWindow));
      while (!d.getElementById("newer").disabled) d.getElementById("newer").click();
      results.at(-1).back = d.getElementById("page").textContent;
    }
    f.remove();
  }
  results.push(await switchLanguage());
  await answer(results);
})();
</script>"""


# Presses the buttons of the playback as a person does; after each one, what the page shows.
PRESS = r"""<!doctype html><meta charset="utf-8"><iframe src="/" style="width:1366px;height:768px"></iframe><script>
const f = document.querySelector("iframe");
(async () => {
  const d = () => f.contentDocument, e = id => d().getElementById(id), seen = {};
  const wait = async (name, ready) => {
    seen[name] = await until(ready) || [e("play-name").textContent, e("play-time").textContent, e("play-reply").textContent];
  };
  const played = () => d().body.classList.contains("playing"), at = () => Number(e("play-at").value);
  await wait("list", () => e("captures")?.options.length === 3);
  await wait("the empty one is marked and not offered", () => e("captures").options[0].textContent.includes("no data from the car") && e("captures").value === "capture_2.log");
  d().querySelector("#tabs [data-tab=capture]").click();
  e("captures").value = "capture_1.log";
  e("play-open").click();
  await wait("opened on the first tab", () => played() && e("play-name").textContent === "capture_1.log" && e("live").classList.contains("on"));
  await wait("it runs", () => at() > 0);
  e("play-speed").value = "30";
  e("play-speed").dispatchEvent(new Event("change"));
  await wait("faster", () => at() > 20);
  e("play-toggle").click();
  await wait("paused", () => e("play-toggle").textContent === "Play");
  e("play-at").value = 10;
  e("play-at").dispatchEvent(new Event("input"));
  await wait("the hour and the speed while the bar is moved", () => /^\d\d:\d\d:\d\d, 0 km\/h$/.test(e("play-moment").textContent));
  e("play-at").dispatchEvent(new Event("change"));
  await wait("moved back", () => e("play-time").textContent.startsWith("0:10 / 1:0") && d().querySelector("#groups b").textContent.startsWith("800"));
  await sleep(1500);
  await wait("still paused", () => at() === 10);
  e("play-close").click();
  await wait("back to live", () => !played() && e("source").textContent.startsWith("capture_2.log"));
  await wait("notes work again", () => !d().querySelector("form.note input").disabled);
  await answer(seen);
})();
</script>"""


# The rows of the table "Link to the board", as the page wrote them.
LINK_ROWS = r"""<!doctype html><meta charset="utf-8"><iframe src="/#capture" style="width:1366px;height:768px"></iframe><script>
const f = document.querySelector("iframe");
(async () => {
  const rows = () => [...(f.contentDocument?.querySelectorAll("#link tr") ?? [])].map(r => [...r.cells].map(c => c.textContent));
  await until(() => rows().length > 3);
  await answer(rows());
})();
</script>"""


# The keys of the old black window, pressed in the page; those typed into a field are only text.
PRESS_KEYS = r"""<!doctype html><meta charset="utf-8"><iframe src="/" style="width:1366px;height:768px"></iframe><script>
const f = document.querySelector("iframe");
(async () => {
  const d = () => f.contentDocument, input = () => d().querySelector("#live form.note input"), reply = () => d().querySelector("#live .reply").textContent;
  await until(() => d()?.querySelector("#groups b"));
  const press = async (key, at = d().body, more = {}) => {
    at.dispatchEvent(new f.contentWindow.KeyboardEvent("keydown", {key, bubbles: true, cancelable: true, ...more}));
    await sleep(300);
  };
  await press("3");
  await until(() => reply().includes("gear 3"));
  await press(" ", d().querySelector("#tabs button"));
  await until(() => reply().includes("marker"));
  await press("4", input());
  await press("p", d().body, {ctrlKey: true});
  await press("x");
  await press("P");
  await until(() => reply().includes("engine started"));
  const said = reply();
  await press("n");
  await answer({"n writes": d().activeElement === input(), reply: said});
})();
</script>"""


# The tab "Board", from the first link to a new version, by its buttons.
PRESS_BOARD = r"""<!doctype html><meta charset="utf-8"><iframe src="/#board" style="width:1366px;height:768px"></iframe><script>
const f = document.querySelector("iframe");
(async () => {
  const e = id => f.contentDocument.getElementById(id), seen = {}, says = (id, text) => () => e(id)?.textContent.includes(text);
  const wait = async (name, ready) => {
    seen[name] = await until(ready) || ["b-link", "b-why", "b-logs", "b-new", "b-turn"].map(id => e(id).textContent);
  };
  await wait("nothing yet", says("b-link", "not linked"));
  e("b-input").value = "http://x";
  e("b-go").click();
  await wait("a wrong address", says("b-why", "not an address"));
  e("b-input").value = "ADDRESS";
  e("b-go").click();
  await wait("found", says("b-go", "Pair"));
  e("b-input").value = "12";
  e("b-go").click();
  await wait("a short code", says("b-why", "6 digits"));
  e("b-input").value = "123456";
  e("b-go").click();
  await wait("linked and copied", () => says("b-link", "Linked over Wi-Fi")() && says("b-logs", "All are on the PC")());
  await wait("a version waits", says("b-new", "V13.7 is ready"));
  e("b-live").click();
  await wait("live off", says("b-live", "Turn live on"));
  e("b-send").click();
  await wait("sent", says("b-new", "V13.6 → V13.7"));
  await wait("it works", () => e("b-steps").querySelectorAll(".good").length === 7);
  e("b-forget").click();
  await wait("sure?", () => says("b-forget", "Press again")() && says("b-link", "Linked over Wi-Fi")());
  e("b-forget").click();
  await wait("forgotten", says("b-link", "not linked"));
  await answer(seen);
})();
</script>"""


# One row of the tab "Board", as it is read by a person.
READ_LIVE = r"""<!doctype html><meta charset="utf-8"><iframe src="/#board" style="width:1366px;height:768px"></iframe><script>
(async () => {
  const text = () => document.querySelector("iframe").contentDocument?.getElementById("b-link-table")?.textContent ?? "";
  await until(() => text().includes("Live"));
  await answer(text());
})();
</script>"""


# The card with the logs: its title, its note, whether the button is off.
READ_LOGS = r"""<!doctype html><meta charset="utf-8"><iframe src="/#board" style="width:1366px;height:768px"></iframe><script>
(async () => {
  const e = id => document.querySelector("iframe").contentDocument?.getElementById(id);
  await until(() => e("b-logs-note")?.textContent);
  await answer([e("b-logs").textContent, e("b-logs-note").textContent, e("b-copy").disabled]);
})();
</script>"""


# Whether the page shows its data.
OPEN = r"""<!doctype html><meta charset="utf-8"><iframe src="/" style="width:1366px;height:768px"></iframe><script>
until(() => document.querySelector("iframe").contentDocument?.getElementById("notice")?.textContent).then(answer);
</script>"""


def serve(test, player, probe=PROBE, link=None):
    """The real server; /probe is the page that measures or presses, and /result takes its answer."""
    answers = queue.Queue()
    server, port = panel.start_server(player, 18813, link or FixedLink(board_state))
    real = server.RequestHandlerClass

    class WithProbe(real):
        def do_GET(self):
            if self.path != "/probe":
                return super().do_GET()
            body = (probe % {"sizes": json.dumps(SIZES), "tabs": json.dumps(TABS)} if probe is PROBE else probe).replace("<script>", "<script>" + COMMON, 1).encode()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_POST(self):
            if self.path != "/result":
                return super().do_POST()
            answers.put(json.loads(self.rfile.read(int(self.headers["Content-Length"]))))
            self.send_response(204)
            self.end_headers()

    show_error = server.handle_error

    def handle_error(*request):
        if not isinstance(sys.exception(), ConnectionError):        # a frame was closed before its answer came
            show_error(*request)

    server.handle_error = handle_error
    server.RequestHandlerClass = WithProbe
    threading.Thread(target=server.serve_forever, daemon=True).start()
    test.addCleanup(server.server_close)
    test.addCleanup(server.shutdown)
    return "http://127.0.0.1:%d" % port, answers


def browsers_with(profile):
    """The processes of the browser that use this profile, also the ones it started again by itself."""
    if os.name != "nt":
        return []
    script = ("Get-CimInstance Win32_Process -Filter \"name='%s'\" | Where-Object { $_.CommandLine -like '*%s*' } | ForEach-Object { $_.ProcessId }"
              % (os.path.basename(window.find_browsers()[0]), os.path.basename(profile)))
    found = subprocess.run(["powershell", "-NoProfile", "-Command", script], capture_output=True, text=True, timeout=120)
    return [int(pid) for pid in found.stdout.split()]


@unittest.skipUnless(window.find_browsers(), "Edge or Chrome is missing: the fit cannot be measured")
class Fit(unittest.TestCase):
    def in_edge(self, player, probe=PROBE, link=None):
        """What the probe answered, from Edge without a window."""
        profile = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, profile, True)
        with mock.patch.object(i18n, "SETTINGS", os.path.join(profile, "settings.json")):
            address, answers = serve(self, player, probe, link)
            # Without the last switch Edge starts itself again as another process and kill() ends only the first one.
            edge = subprocess.Popen([window.find_browsers()[0], "--headless=new", "--disable-gpu", "--no-first-run", "--window-size=2000,1200",
                                     "--edge-skip-compat-layer-relaunch", "--user-data-dir=" + profile, address + "/probe"],
                                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            try:
                found = answers.get(timeout=300)
            except queue.Empty:
                self.fail("the page did not answer")
            finally:
                edge.kill()
                edge.wait()
                for pid in browsers_with(profile):          # whatever it still started by itself
                    subprocess.run(["taskkill", "/F", "/PID", str(pid)], capture_output=True)
        self.assertFalse(isinstance(found, dict) and found.get("error"), found)
        return found

    def measure(self, make_state, link=None):
        started = i18n.language()
        *results, switch = self.in_edge(Fixed(make_state), link=link and FixedLink(link))
        self.assertEqual(len(results), len(SIZES) * len(TABS))
        for r in results:
            with self.subTest(size=(r["width"], r["height"]), tab=r["tab"]):
                self.assertEqual(r["problems"], [])
                self.assertEqual(r["language"], started)
        return results, switch["seen"]

    @in_both_languages
    def test_everything_present_and_long_texts(self):
        self.assertEqual(len(full_engine()), 12)          # every part of EngineState.summary
        results, switched = self.measure(full_state)
        for r in results:
            with self.subTest(size=(r["width"], r["height"]), tab=r["tab"]):
                self.assertEqual(r["status"], tr("the capture is running"))
                if r["tab"] == "live":
                    self.assertEqual((r["values"], r["missing"], r["charts"]), (len(decode.VALUES), 0, len(page_state.CHARTS)))
                    self.assertGreater(r["latest"], 1)
                if r["tab"] == "events":
                    spans = [tuple(map(int, re.findall(r"\d+", p))) for p in r["pages"]]
                    self.assertTrue(all(x[2] == 300 for x in spans), spans)
                    self.assertEqual((spans[0][0], spans[-1][1], r["back"]), (1, 300, r["pages"][0]))
                    self.assertTrue(all(a[1] + 1 == b[0] for a, b in zip(spans, spans[1:])), spans)
        romanian = ["ro", "Evenimente", "Scrie", "Nota: urc panta", "captura merge", "Mers", "RO"]
        english = ["en", "Events", "Write", "Note: going uphill", "the capture is running", "Driving", "EN"]
        self.assertEqual(switched, [english, romanian] if i18n.language() == "ro" else [romanian, english])

    @in_both_languages
    def test_the_car_in_the_table_of_the_capture(self):
        def state(**car):
            s = full_state()
            s["info"] = {"fw": "V13.9", "mode": "NORMAL", **car}
            return s
        whole = dict(car="Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual", car_name="Skoda Octavia 3, 2016", vin="TMBZZZNEZG0000000",
                     engine_code="CRMB (2.0 TDI)", gearbox="manual")
        rows = dict(self.in_edge(Fixed(lambda: state(**whole)), LINK_ROWS))
        self.assertEqual([rows.get(tr(k)) for k in ("Recognised car", "VIN", "Engine code", "Gearbox")],
                         ["Skoda Octavia 3, 2016", "TMBZZZNEZG0000000", "CRMB (2.0 TDI)", tr("manual")])
        rows = dict(self.in_edge(Fixed(lambda: state(car_name="Skoda", gearbox="DSG 7 DQ200")), LINK_ROWS))
        self.assertEqual([rows.get(tr(k)) for k in ("Recognised car", "VIN", "Engine code", "Gearbox")], ["Skoda", None, None, "DSG 7 DQ200"])
        old = dict(self.in_edge(Fixed(lambda: state(car="Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual")), LINK_ROWS))     # read by PC 3.6
        self.assertEqual((old.get(tr("Recognised car")), tr("VIN") in old), ("Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual", False))
        self.assertNotIn(tr("Recognised car"), dict(self.in_edge(Fixed(lambda: state()), LINK_ROWS)))

    @in_both_languages
    def test_the_hidden_browser_is_closed(self):
        """Edge can start itself again as another process; none of them may stay after the test."""
        make, made = tempfile.mkdtemp, []
        with mock.patch.object(tempfile, "mkdtemp", side_effect=lambda: made.append(make()) or made[-1]):
            self.in_edge(Fixed(empty_state))
        time.sleep(3)
        self.assertEqual(browsers_with(made[0]), [])

    def test_nothing_received_yet(self):
        for r in self.measure(empty_state)[0]:
            self.assertEqual(r["status"], tr("waiting for a capture"))

    @in_both_languages
    def test_playing_an_old_capture(self):
        for r in self.measure(played_state)[0]:
            self.assertEqual(r["play"], ["capture_20260101_100000_10.log", "9:43:20 / 9:59:59", "30", 60])
            self.assertEqual(r["moment"], ["13:46", "23:30:00, 250 km/h", "23:46"])
            self.assertEqual(r["notice"], tr("LIVE, NOW: regeneration in progress. Do not stop the engine."))
            self.assertEqual(r["disabled"], 0, "notes must wait while an old capture is played")

    @in_both_languages
    def test_playing_a_capture_without_the_car(self):
        def state():
            s = empty_state()
            s.update(file="capture_1.log", playback={"at": 5.0, "length": 559.0, "playing": True, "speed": 1, "live_regen": False, "car": False})
            return s
        for r in self.measure(state)[0]:
            self.assertIn(tr("Choose another one in the tab Capture.") if i18n.language() == "en" else "Alege alta in fila Captura.", r["notice"])

    @in_both_languages
    def test_what_the_black_window_said_is_in_the_page(self):
        for bad in (False, True):
            def state():
                return {**empty_state(), "capture": {"text": tr("PORT IN USE by another program (close the Serial Monitor / Arduino)"), "bad": bad}}
            for r in self.measure(state)[0]:
                self.assertEqual(r["notice"], tr("PORT IN USE by another program (close the Serial Monitor / Arduino)"))

    def test_a_file_whose_connection_breaks(self):
        """One broken connection among the files of the page: it must start all the same."""
        i18n.set_language("en")
        for name in ("/js/charts.js", "/js/main.js", "/style.css"):
            make, broken = panel.handler, []

            def handler(*a):
                class Breaks(make(*a)):
                    def answer(self, *what):
                        if self.path == name and not broken:
                            broken.append(name)
                            self.close_connection = True
                            return self.connection.shutdown(socket.SHUT_RDWR)
                        return super().answer(*what)
                return Breaks
            with self.subTest(file=name), mock.patch.object(panel, "handler", handler):
                self.assertEqual(self.in_edge(Fixed(empty_state), OPEN), "No event yet")
                self.assertEqual(broken, [name])

    def test_a_pc_that_stops_for_a_moment(self):
        """The page asks for its files all at once; while nobody takes the questions, they must wait, not be refused."""
        i18n.set_language("en")
        accept, asked = panel.Server.get_request, itertools.count(1)

        def late(server):
            if next(asked) == 7:            # while the files of main.js are asked for
                time.sleep(4)
            return accept(server)
        with mock.patch.object(panel.Server, "get_request", late):
            self.assertEqual(self.in_edge(Fixed(empty_state), OPEN), "No event yet")

    def test_one_key_is_one_note(self):
        notes = []

        class Notes(Fixed):
            def write_note(self, text):
                notes.append(text)
                return True
        i18n.set_language("en")
        seen = self.in_edge(Notes(full_state), PRESS_KEYS)
        self.assertEqual(notes, ["gear 3", "marker", "engine started"])
        self.assertEqual(seen, {"n writes": True, "reply": "Saved: engine started"})

    def test_buttons_of_the_playback(self):
        folder = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, folder, True)
        for i, rpm in ((1, 800), (2, 1500)):
            c = Car()
            c.drive(rpm, 0, 65)
            with open(os.path.join(folder, "capture_%d.log" % i), "wb") as f:
                f.write(b"".join(c.b))
            os.utime(f.name, (i, i))
        source = follower.Follower(folder)
        while source.step():
            pass
        self.addCleanup(source.f.close)
        with open(os.path.join(folder, "capture_3.log"), "wb") as f:        # the board on the desk
            f.write(b"".join(x for x in c.b if b",R," not in x))
        player = Player(source)
        self.addCleanup(player.close)
        i18n.set_language("en")
        # The playback gets its own clock: 0.1 s at every look.
        ticks = itertools.count()
        with mock.patch.object(playback, "time", SimpleNamespace(monotonic=lambda: next(ticks) / 10)):
            seen = self.in_edge(player, PRESS)
        for step, result in seen.items():
            self.assertIs(result, True, step)

    @in_both_languages
    def test_the_board_in_every_state(self):
        with mock.patch(__name__ + ".TABS", ("board",)):
            for state in (first_link, lambda: board_state(info={"live": {"on": False, "allowed": False, "dropped": 0}}), lambda: board_state(link="lost", why=tr("the board does not answer; is it on and in the same network?")), sending,
                          lambda: sending(step="send", error=tr("the new version did not work; the board went back to the old one"))):
                self.measure(empty_state, state)

    @in_both_languages
    def test_the_board_over_the_cable_fits(self):
        with mock.patch(__name__ + ".TABS", ("board",)):
            self.measure(empty_state, by_cable)

    def test_the_logs_over_the_cable(self):
        """Without Wi-Fi: the button works, and an older board says what it needs."""
        i18n.set_language("en")
        for state, title, note, disabled in (
                (by_cable(), "Copying over the cable", "busy", True),
                (board_state(link="none", info={}, logs={"by": "cable", "now": "", "error": ""}), "40 new", "40 copied", False),
                (board_state(link="none", info={}, logs={"by": "cable", "now": "", "error": "", "waits": True}), "40 new", "after the engine stops", False),
                (first_link(), "by cable or Wi-Fi", "only from V13.7 on; the board has V13.6", True)):
            got = self.in_edge(Fixed(empty_state), READ_LOGS, FixedLink(lambda s=state: s))
            self.assertIn(title, got[0])
            self.assertIn(note, got[1])
            self.assertEqual(got[2], disabled)

    def test_live_turned_off_on_the_board(self):
        i18n.set_language("en")
        for allowed, text in ((False, "turned off on the board"), (True, "on when the cable is missing")):
            state = board_state(info={"live": {"on": False, "allowed": allowed, "dropped": 0}})
            self.assertIn(text, self.in_edge(Fixed(empty_state), READ_LIVE, FixedLink(lambda: state)))

    def test_buttons_of_the_board(self):
        import test_board_link
        link = test_board_link.Versions("test_sending")
        link.setUp()
        self.addCleanup(link.doCleanups)
        i18n.set_language("en")
        link.link.command({"forget": True})
        link.link.step(0)
        link.net.code = "123456"
        test_board_link.board_find.save(copy=True)
        link.press()
        link.link.start()
        with mock.patch.object(test_board_link.board_link, "LOOK_S", 0.1):
            seen = self.in_edge(Fixed(empty_state), PRESS_BOARD.replace("ADDRESS", link.net.address), link.link)
        for step, result in seen.items():
            self.assertIs(result, True, step)

    def test_old_capture(self):
        for r in self.measure(old_state)[0]:
            self.assertTrue(r["status"].startswith("nothing written for 27 h"), r["status"])


class Files(unittest.TestCase):
    def read(self, name):
        with open(os.path.join(app_info.WEB_DIR, name), encoding="utf-8") as f:
            return f.read()

    def test_every_value_has_exactly_one_place(self):
        groups = re.search(r"GROUPS = \[(.*?)\n\];", self.read("js/values.js"), re.S)[1]
        placed = re.findall(r'"([a-z0-9_]+)"', groups)
        self.assertEqual(sorted(placed), sorted(decode.VALUES))
        self.assertEqual(sorted(WIDEST), sorted(decode.VALUES))

    def test_served_files(self):
        url = serve(self, Fixed(empty_state))[0]
        for address, (_, kind) in web_files.list_files(app_info.WEB_DIR).items():
            with urllib.request.urlopen(url + address, timeout=5) as answer:
                self.assertEqual(answer.headers["Content-Type"], kind)
                self.assertNotIn("unsafe", answer.headers["Content-Security-Policy"])
        for address in ("/../panel.py", "/js/../../panel.py", "/js", "/index.html", "/js/%2e%2e/style.css"):
            with self.assertRaises(urllib.error.HTTPError) as error:
                urllib.request.urlopen(url + address, timeout=5)
            self.assertEqual(error.exception.code, 404)
            error.exception.close()

    def test_nothing_from_the_internet(self):
        for path, _ in web_files.list_files(app_info.WEB_DIR).values():
            with open(path, encoding="utf-8") as f:
                self.assertNotRegex(f.read(), r"https?://|@import")


class Folders(unittest.TestCase):
    def test_captures_are_next_to_the_app(self):
        self.assertEqual(app_info.CAPTURES_DIR, os.path.join(ROOT, "captures"))
        for name in ("START.bat", "extra/PANEL.bat", "extra/ANALYZE.bat", "extra/REPLAY.bat"):
            with open(os.path.join(ROOT, name), encoding="ascii") as f:
                script = re.search(r'"%~dp0(.+?\.py)"', f.read())[1]
            self.assertTrue(os.path.exists(os.path.join(ROOT, os.path.dirname(name), script)), script)


if __name__ == "__main__":
    unittest.main()
