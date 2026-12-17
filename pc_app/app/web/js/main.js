// The page asks /state once a second and writes the open tab. It only shows: the capture and
// the calculations are in recorder.py and live.py.
import {byId, element} from "./dom.js";
import {duration, number} from "./format.js";
import {LANGUAGES, language, tr, useLanguage} from "./i18n.js";
import {showValues} from "./values.js";
import {showCharts} from "./charts.js";
import {showAll, showLatest} from "./events.js";
import {showCapture, showTrip} from "./tables.js";
import {listCaptures, showPlayback, startPlayback} from "./playback.js";
import {showBoard} from "./board.js";
import "./notes.js";

const STALE_S = 5, NEAR_REGENERATION = 95;
const LIVE_MS = 1000, PLAYBACK_MS = 500;
const tabs = [...byId("tabs").children];
let state = null, open = "live", builtIn = "";      // builtIn: the language in which "Live" was built

const isLive = () => Boolean(state.file) && state.age < STALE_S;

const SHOW = {
  live: () => {
    const rebuild = builtIn !== language();
    builtIn = language();
    showValues(state, isLive(), rebuild);
    showCharts(state, rebuild);
    showLatest(state.events, state.file);
  },
  trip: () => showTrip(state),
  events: () => showAll(state.events, state.file),
  capture: () => showCapture(state),
  board: () => showBoard(),
};

function showHeader() {
  byId("status").textContent = !state.file ? tr("waiting for a capture") : !state.frames ? tr("waiting for the board")
    : isLive() ? tr("the capture is running") : tr("nothing written for {time}", {time: duration(state.age)});
  byId("status").className = isLive() && state.frames ? "good" : "warn";
  byId("source").textContent = byId("source").title = state.file + (state.info.fw ? `, ${tr("board")} ${state.info.fw}` : "");
  for (const button of byId("languages").children) button.setAttribute("aria-pressed", button.dataset.code === language());
}

/** One line under the header, always there, so that nothing moves when a message comes. */
function showNotice() {
  const line = byId("notice"), near = state.values.near_regen, last = state.events[0];
  if (state.playback?.live_regen) {
    line.className = "alarm";
    line.textContent = tr("LIVE, NOW: regeneration in progress. Do not stop the engine.");
  } else if (state.playback?.car === false) {
    line.className = "soft";
    line.textContent = tr("Nothing came from the car in this capture, so there is nothing to see. Choose another one in the tab Capture.");
  } else if (state.playback && state.regen) {
    line.className = "soft";
    line.textContent = tr("In this old drive: regeneration in progress for {time}.", {time: duration(state.regen_s || 0)});
  } else if (!state.playback && state.capture?.bad) {
    line.className = "alarm";
    line.textContent = state.capture.text;
  } else if (state.regen && state.running) {
    line.className = "alarm";
    line.textContent = tr("Regeneration in progress for {time}. Do not stop the engine.", {time: duration(state.regen_s || 0)});
  } else if (!state.playback && state.capture?.text) {
    line.className = "soft";
    line.textContent = state.capture.text;
  } else if (near && near[0] >= NEAR_REGENERATION) {
    line.className = "soft";
    line.textContent = tr("The ECU announces that the regeneration is near ({percent}%).", {percent: number(near[0], 0)});
  } else {
    line.className = "";
    line.textContent = last ? tr("Latest event: {time} {text}", {time: last[0], text: last[2]}) : tr("No event yet");
  }
}

function show() {
  for (const tab of tabs) {
    const on = tab.dataset.tab === open;
    tab.setAttribute("aria-selected", on);
    byId(tab.dataset.tab).classList.toggle("on", on);
  }
  document.body.classList.toggle("charts", open === "live");
  if (!state) return;
  showHeader();
  showNotice();
  SHOW[open]();
}

async function load() {
  try {
    const answer = await fetch("/state?minutes=" + byId("minutes").value);
    state = await answer.json();
    await useLanguage(state.language);
    document.body.classList.remove("loading");
    showPlayback(state);
    show();
  } catch (error) {
    console.error(error);
    document.body.classList.remove("loading");
    byId("status").textContent = tr("the panel stopped; start it again");
    byId("status").className = "bad";
  }
}

async function refresh() {
  await load();
  setTimeout(refresh, state?.playback ? PLAYBACK_MS : LIVE_MS);
}

for (const tab of tabs) {
  tab.onclick = () => {
    open = tab.dataset.tab;
    if (open === "capture") listCaptures();
    show();
  };
}
for (const code of LANGUAGES) {
  const button = element("button", "", code.toUpperCase());
  button.type = "button";
  button.dataset.code = code;
  button.onclick = async () => {
    await fetch("/language", {method: "POST", headers: {"X-Panel": "1"}, body: code}).catch(console.error);
    await load();
    listCaptures();
  };
  byId("languages").append(button);
}
startPlayback(opened => {
  if (opened) open = "live";
  return load();
});
if (location.hash.slice(1) in SHOW) open = location.hash.slice(1);
// In its own window (window.py) the page takes the whole screen; in a browser tab this does nothing.
if (matchMedia("(display-mode: standalone)").matches) {
  moveTo(screen.availLeft ?? 0, screen.availTop ?? 0);
  resizeTo(screen.availWidth, screen.availHeight);
}
addEventListener("resize", show);
// Nothing comes on it; it breaks when the page is closed, and then the program stops too (window.py, Tab).
new EventSource("/alive");
refresh().then(listCaptures);       // after the language is known
