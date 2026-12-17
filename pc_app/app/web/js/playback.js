// Playing an old capture: the row of buttons under the header and the list in the tab "Capture".
import {byId, element, setText} from "./dom.js";
import {clock} from "./format.js";
import {tr} from "./i18n.js";

const SPEEDS = [1, 2, 5, 10, 30];
const at = byId("play-at"), speed = byId("play-speed");
let current = null, speedNow = null, moving = false, changed = () => {};

/** 75 -> "1:15", 4000 -> "1:06:40" */
function time(seconds) {
  const s = Math.floor(seconds), two = n => String(n).padStart(2, "0");
  return s < 3600 ? `${Math.floor(s / 60)}:${two(s % 60)}` : `${Math.floor(s / 3600)}:${two(Math.floor(s / 60) % 60)}:${two(s % 60)}`;
}

/** captura_20260101_100000.log, 4200000 -> "2026-12-16 12:34, 4 MB" */
function title(name, bytes, car) {
  const d = /(\d{4})(\d\d)(\d\d)_(\d\d)(\d\d)\d\d/.exec(name), size = Math.max(1, Math.round(bytes / 1e6));
  return `${d ? `${d[1]}-${d[2]}-${d[3]} ${d[4]}:${d[5]}` : name}, ${size} MB${car === false ? `, ${tr("no data from the car")}` : ""}`;
}

async function command(wish) {
  let done = false;
  try {
    done = (await fetch("/playback", {method: "POST", headers: {"X-Panel": "1"}, body: JSON.stringify(wish)})).ok;
  } catch { /* the panel stopped; the header says it too */ }
  await changed(done && "open" in wish);
  return done;
}

export function showPlayback(state) {
  current = state.playback;
  speedNow = state.values.speed?.[0] ?? null;
  document.body.classList.toggle("playing", Boolean(current));
  // Notes and comparisons belong to the drive being recorded, not to an old one.
  for (const e of document.querySelectorAll("form.note *, #compare *, #reset")) e.disabled = Boolean(current);
  if (!current) return;
  setText(byId("play-name"), state.file);
  setText(byId("play-toggle"), current.playing ? tr("Pause") : tr("Play"));
  speed.value = current.speed;
  at.max = current.length;
  if (!moving) at.value = current.at;
  showTime();
}

/** The hour of the recording and the speed of the car: now, or where the bar is being moved. */
function showTime() {
  const second = Number(at.value), {start, step, speeds} = current;
  const speed = moving ? speeds?.[Math.floor(second / step)] : speedNow;
  const hour = start == null ? "" : `${clock(start + second)}, `;
  setText(byId("play-moment"), `${hour}${speed == null ? "--" : Math.round(speed)} km/h`);
  setText(byId("play-from"), start == null ? "" : clock(start).slice(0, 5));
  setText(byId("play-to"), start == null ? "" : clock(start + current.length).slice(0, 5));
  setText(byId("play-time"), `${time(second)} / ${time(at.max)}`);
}

export async function listCaptures() {
  const list = byId("captures"), chosen = list.value;
  try {
    const captures = await (await fetch("/captures")).json();
    list.replaceChildren(...captures.map(([name, bytes, car]) => {
      const option = element("option", "", title(name, bytes, car));
      option.value = name;
      return option;
    }));
    // At first, the newest one with something to see.
    const offered = captures.find(([name]) => name === chosen) ?? captures.find(([, , car]) => car);
    if (offered) list.value = offered[0];
  } catch { /* the panel stopped */ }
  byId("play-open").disabled = !list.options.length;
}

/** whenChanged(opened): called after every command; opened: another capture is on the screen. */
export function startPlayback(whenChanged) {
  changed = whenChanged;
  speed.append(...SPEEDS.map(n => {
    const option = element("option", "", `${n}x`);
    option.value = n;
    return option;
  }));
  byId("play-toggle").onclick = () => command({playing: !current.playing});
  byId("play-close").onclick = () => command({close: true});
  speed.onchange = () => command({speed: Number(speed.value)});
  at.oninput = () => {
    moving = true;
    showTime();
  };
  at.onchange = async () => {
    await command({at: Number(at.value)});
    moving = false;
  };
  byId("play-form").onsubmit = async e => {
    e.preventDefault();
    const reply = byId("play-reply");
    byId("play-open").disabled = true;
    reply.textContent = tr("Reading the whole capture...");
    reply.textContent = await command({open: byId("captures").value}) ? "" : tr("There is nothing to play in this file.");
    byId("play-open").disabled = false;
  };
}
