// Notes: written in <capture>_note.csv by follower.py, from where the report takes them.
import {byId} from "./dom.js";
import {tr} from "./i18n.js";

// One key = one note, as in the black window (console.py).
const KEYS = {1: "gear 1", 2: "gear 2", 3: "gear 3", 4: "gear 4", 5: "gear 5", 6: "gear 6", 0: "gear 0 neutral",
  b: "Bosch session", s: "standard session", v: "VCDS connected", o: "engine stopped", p: "engine started", " ": "marker"};

async function send(text, reply, input) {
  let saved = false;
  try {
    saved = (await fetch("/note", {method: "POST", headers: {"X-Panel": "1"}, body: text})).ok;
  } catch { /* the panel stopped; the header says it too */ }
  reply.textContent = saved ? tr("Saved: {text}", {text}) : tr("It was not saved.");
  if (saved && input) input.value = "";
}

for (const form of document.querySelectorAll("form.note")) {
  const input = form.querySelector("input"), reply = form.parentNode.querySelector(".reply");
  form.onsubmit = e => {
    e.preventDefault();
    const text = input.value.trim();
    if (text) send(text, reply, input);
    else reply.textContent = tr("Write the note first.");
  };
}

/** The place for a note in the open tab; in the tabs without one, the keys do nothing. */
const openForm = () => [...document.querySelectorAll("form.note")].find(form => form.offsetParent && !form.querySelector("input").disabled);

addEventListener("keydown", e => {
  const key = e.key.toLowerCase(), form = openForm();
  if (!form || e.ctrlKey || e.altKey || e.metaKey || e.repeat || ["INPUT", "SELECT"].includes(e.target.tagName)) return;
  if (key === "n") form.querySelector("input").focus();
  else if (Object.hasOwn(KEYS, key)) send(tr(KEYS[key]), form.parentNode.querySelector(".reply"));
  else return;
  e.preventDefault();               // the letter does not get into the note, the space presses no button
});

byId("compare").onsubmit = e => {
  e.preventDefault();
  const what = e.target.querySelector("select").value, input = e.target.querySelector("input"), value = input.value.trim();
  if (/^\d+([.,]\d+)?$/.test(value)) send(`${tr("dash")} ${tr(what)} ${value}`, byId("compare-reply"), input);
  else byId("compare-reply").textContent = tr("Write only the figure on the car's display, for example 5.8.");
};
byId("reset").onclick = () => send(`${tr("dash")} zero`, byId("compare-reply"));
