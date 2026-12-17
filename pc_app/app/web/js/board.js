// The tab "Board": the link over Wi-Fi, the logs from the card (over the cable too), a new version for the board.
// It only shows /board and leaves wishes; the work is done in board_link.py.
import {byId, element, fillTable, setText} from "./dom.js";
import {number} from "./format.js";
import {tr} from "./i18n.js";

const GOOD_DBM = -67, WEAK_DBM = -78, SURE_MS = 4000;
const STEPS = ["confirm", "send", "write", "restart", "trial", "done"];
let state = null;
let sure = 0;                        // until when a second press on Forget is the yes

const size = bytes => bytes < 1e5 ? `${number(Math.max(1, Math.round(bytes / 1000)), 0)} kB` : `${number(bytes / 1e6, 1)} MB`;
const show = (id, on) => { byId(id).hidden = !on; };

/** LOG/20261216_115000.csv -> "2026-12-16 11:50" */
function title(name) {
  const d = /(\d{4})(\d\d)(\d\d)_(\d\d)(\d\d)/.exec(name), file = name.split("/").pop();
  const what = name.startsWith("SHOT/") ? tr("picture") : /_EV/.test(file) ? tr("events") : tr("log");
  return d ? `${d[1]}-${d[2]}-${d[3]} ${d[4]}:${d[5]}, ${what}` : file;
}

async function wish(what) {
  try {
    const done = (await fetch("/board", {method: "POST", headers: {"X-Panel": "1"}, body: JSON.stringify(what)})).ok;
    await showBoard();
    return done;
  } catch { /* the panel stopped; the header says it too */ }
  return false;
}

/** rows: [state, text]; state: done, now or later. */
function steps(list, rows) {
  list.replaceChildren(...rows.map(([when, text]) => {
    const row = element("li", {done: "good", now: "", later: "dim"}[when]);
    row.append(element("b", "", {done: "✓", now: "▸", later: "·"}[when]), element("span", "", text));
    return row;
  }));
}

function linkTitle(busy) {
  if (busy) return [tr("A new version is being sent"), "warn"];
  return {
    none: [tr("The board is not linked"), "warn"], searching: [tr("Looking for the board..."), "warn"],
    found: [tr("The board is found; write its code"), "warn"], lost: [tr("The board does not answer"), "warn"],
    ok: [tr("Linked over Wi-Fi"), "good"],
  }[state.link];
}

function showLink(busy) {
  const {link, info} = state, first = link === "none" || link === "found", found = link === "found";
  const [text, colour] = linkTitle(busy);
  setText(byId("b-link"), text);
  byId("b-link").className = `big ${colour}`;
  const signal = info.rssi >= GOOD_DBM ? tr("strong") : info.rssi >= WEAK_DBM ? tr("weak") : tr("very weak");
  const live = info.live ?? {};
  fillTable(byId("b-link-table"), link === "ok" ? [
    [tr("The board's program"), state.fw], [tr("Signal"), `${signal} (${info.rssi} dBm)`],
    [tr("Live over Wi-Fi"), !state.live ? tr("off") : live.on ? tr("on, {n} lost", {n: live.dropped ?? 0}) :
      live.allowed === false ? tr("turned off on the board, in Connection") : tr("on when the cable is missing")],
    [tr("Engine"), info.engine === "off" ? tr("stopped") : tr("running")],
    // Told by the board from V13.9 on; an older program does not have the row.
    ...("car" in info ? [[tr("Recognised car"), info.car || tr("not recognised yet")]] : [])] : []);
  show("b-first", first);
  steps(byId("b-first"), [
    [found ? "done" : "now", tr("On the board: from the first page, drag to the right, to Connection")],
    [found ? "done" : "later", tr("Turn Wi-Fi on and choose the same network as the PC")],
    [found ? "done" : "later", tr("Press Find the board here")],
    [found ? "now" : "later", tr("On the board press Link, then write its 6 digits here")]]);
  show("b-form", first);
  setText(byId("b-go"), found ? tr("Pair") : tr("Find the board"));
  const input = byId("b-input"), hint = found ? tr("the 6 digits") : tr("address, only if it is not found");
  if (input.placeholder !== hint) {
    input.placeholder = hint;
    input.setAttribute("aria-label", hint);
    input.value = "";
  }
  setText(byId("b-forget"), Date.now() < sure ? tr("Press again to forget") : tr("Forget"));
  byId("b-forget").classList.toggle("bad", Date.now() < sure);
  setText(byId("b-live"), state.live ? tr("Turn live off") : tr("Turn live on"));
  for (const id of ["b-live", "b-again", "b-forget"]) {
    show(id, !first);
    byId(id).disabled = busy;
  }
  setText(byId("b-why"), state.why || (first ? tr("The cable works as before, without this.") : ""));
  byId("b-why").className = state.why && link !== "searching" ? "warn" : "dim";
}

function showLogs(busy) {
  const logs = state.logs, cable = logs.by === "cable", linked = Boolean(logs.by);
  const running = cable ? logs.waits : linked && state.info.engine !== "off";
  setText(byId("b-logs"), !linked && !logs.new ? tr("They appear when the board is linked, by cable or Wi-Fi")
    : logs.now ? cable ? tr("Copying over the cable...") : tr("Copying over Wi-Fi...")
    : logs.new ? tr("{n} new, {size}", {n: logs.new, size: size(logs.bytes)}) : tr("All are on the PC"));
  byId("b-logs").className = linked || logs.new ? "big" : "dim";
  const rows = logs.first.map(([name, bytes]) => [title(name), name === logs.now ? `${size(logs.done)} / ${size(bytes)}` : size(bytes)]);
  if (logs.new > rows.length) rows.push([tr("{n} more", {n: logs.new - rows.length}), ""]);
  fillTable(byId("b-logs-table"), rows);
  byId("b-copy").disabled = busy || !linked || !logs.new || Boolean(logs.now) || !cable && running;
  byId("b-by-itself").checked = logs.by_itself;
  setText(byId("b-logs-note"), logs.error || (running ? tr("They are copied after the engine stops.")
    : logs.old && !linked ? tr("Over the cable only from V13.7 on; the board has {version}. Over Wi-Fi it works.", {version: logs.old})
    : logs.copied ? tr("{n} copied since the start.", {n: logs.copied}) : ""));
  byId("b-logs-note").className = logs.error ? "warn" : "dim";
}

function showVersion(busy) {
  const v = state.version, linked = state.link === "ok" || busy, newest = v.files.find(x => x[2]), list = byId("b-version");
  const names = v.files.map(x => x[0]);
  if ([...list.options].map(x => x.value).join() !== names.join()) {
    list.replaceChildren(...names.map(name => element("option", "", name)));
    if (newest) list.value = newest[0];
  }
  const sending = busy || v.step && !v.error;
  setText(byId("b-new"), v.step ? `${v.before} → ${v.target}` : !linked ? tr("It appears when the board is linked")
    : newest ? tr("{version} is ready to be sent", {version: newest[0]}) : names.length ? tr("The board has the newest version") : tr("No version to send"));
  byId("b-new").className = linked || v.step ? "big" : "dim";
  show("b-steps", v.step);
  const at = STEPS.indexOf(v.step), when = i => v.step === "done" || i < at ? "done" : i === at ? "now" : "later";
  const part = v.step === "send" ? ` ${size(v.sent)} / ${size(v.size)}` : "";
  steps(byId("b-steps"), [["done", tr("The file was checked")], [when(0), tr("Press Install on the board's screen")],
    [when(1), tr("The program goes to the board") + part], [when(2), tr("The board writes it; its screen is dark for half a minute")],
    [when(3), tr("The board restarts")], [when(4), tr("The board tries the new version")],
    [when(5), tr("{version} works", {version: v.target})]]);
  const bad = v.bad.length ? tr("{file} cannot be sent: {why}", {file: v.bad[0][0], why: v.bad[0][1]}) : "";
  setText(byId("b-turn"), v.error || (v.step === "confirm" ? tr("Now it is your turn: press Install on the board.")
    : busy ? tr("Do not turn the board off.") : bad || tr("The files are in the folder pc_app/firmware. Nothing is installed until you press Install on the board.")));
  byId("b-turn").className = v.error || busy ? "callout" : "dim";
  show("b-send-form", !busy && linked && names.length);
  byId("b-send").disabled = state.info.engine !== "off";
  setText(byId("b-send"), sending || v.error ? tr("Send again") : tr("Send to the board"));
  show("b-cancel", busy && v.step === "confirm");
}

export async function showBoard() {
  try {
    state = await (await fetch("/board")).json();
  } catch { return; }                  // the header says that the panel stopped
  const v = state.version, busy = Boolean(v.step) && v.step !== "done" && !v.error;
  showLink(busy);
  showLogs(busy);
  showVersion(busy);
}

byId("b-form").onsubmit = e => {
  e.preventDefault();
  const text = byId("b-input").value.trim();
  wish(state?.link === "found" ? {pair: text} : {find: text}).then(done => {
    if (!done) setText(byId("b-why"), state?.link === "found" ? tr("Write the 6 digits from the board.") : tr("This is not an address."));
  });
};
byId("b-live").onclick = () => wish({live: !state.live});
byId("b-again").onclick = () => wish({find: ""});
// Without this link the board must be paired again, at the board, so one press is not enough.
byId("b-forget").onclick = () => {
  const yes = Date.now() < sure;
  sure = yes ? 0 : Date.now() + SURE_MS;
  return yes ? wish({forget: true}) : showBoard();
};
byId("b-copy").onclick = () => wish({copy_now: true});
byId("b-folder").onclick = () => wish({folder: true});
byId("b-by-itself").onchange = e => wish({copy: e.target.checked});
byId("b-send-form").onsubmit = e => {
  e.preventDefault();
  wish({send: byId("b-version").value});
};
byId("b-cancel").onclick = () => wish({cancel: true});
