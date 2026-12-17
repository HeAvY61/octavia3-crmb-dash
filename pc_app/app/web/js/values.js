// The grouped values. Every value known by decode.py has a fixed place here, also when the ECU
// did not send it yet: nothing moves on the screen when a new value arrives.
import {byId, element, setText} from "./dom.js";
import {number} from "./format.js";
import {tr} from "./i18n.js";

// main: large; rows: one line each, where an array puts several values on the same line.
export const GROUPS = [
  {title: "Driving", main: ["rpm", "speed", "gear"], rows: ["fuel_rate", "pedal", "load", "torque"]},
  {title: "Temperatures", main: ["coolant", "oil"], rows: ["coolant_2", "outside", "intake", "intercooler"]},
  {title: "DPF filter", main: ["soot_m", "near_regen"],
    rows: ["soot", "ash", "regen_km", "dpf_raw", ["egt1", "egt3", "egt4"]]},
  {title: "Air and injection", main: ["boost", "rail"], rows: ["air", ["lambda", "lambda2"], "egr", ["throttle_c", "throttle"]]},
  {title: "ECU and battery", main: ["volts", "codes"], rows: ["run_time", "km_since_clear", "warmups", "km_with_lamp"]},
];

// Other names than in decode.py, where the place is small or a line has several values.
const LABELS = {
  gear: "Gear", near_regen: "To regeneration", boost: "Turbo", rail: "Rail", volts: "Voltage", codes: "Fault codes",
  dpf_raw: "DPF pressure", egt1: "EGT 1 / 3 / 4", lambda: "Lambda 1 / 2", throttle_c: "Throttle asked / actual",
};

// Seconds after which a value is old, for those the board asks for seldom. The others: 15 s.
const MAX_AGE = {
  run_time: 90, km_since_clear: 90, warmups: 90, km_with_lamp: 90, coolant_2: 90, lambda2: 60, throttle: 40, throttle_c: 40,
  oil: 60, soot: 90, soot_m: 90, ash: 120, regen_km: 90, outside: 60, codes: 60, dpf_raw: 60,
  egt1: 60, egt3: 60, egt4: 60, near_regen: 30,
};

const WARN = {ash: v => v > 65, soot_m: v => v >= 20, codes: v => v > 0};

const nodes = {};      // key -> where its value is written

/** The values of `keys`, separated by "/", then their common unit. */
function valueBox(keys, names) {
  const box = element("b"), unit = names[keys[0]][1];
  keys.forEach((key, i) => {
    if (i) box.append(element("small", "", " / "));
    nodes[key] = element("span", "", "--");
    box.append(nodes[key]);
  });
  if (unit) box.append(element("small", "", " " + unit));
  return box;
}

function place(className, keys, names) {
  const box = element("div", className), label = LABELS[keys[0]];
  box.append(element("label", "", label ? tr(label) : names[keys[0]][0]), valueBox(keys, names));
  return box;
}

function build(names) {
  byId("groups").replaceChildren(...GROUPS.map(group => {
    const card = element("section", "card"), main = element("div", "main-values");
    main.append(...group.main.map(key => place("", [key], names)));
    card.append(element("h2", "", tr(group.title)), main, ...group.rows.map(row => place("row", [].concat(row), names)));
    return card;
  }));
}

/** rebuild: the language changed, so the names are written again. */
export function showValues(state, live, rebuild) {
  if (rebuild || !Object.keys(nodes).length) build(state.names);
  for (const [key, node] of Object.entries(nodes)) {
    const known = state.values[key];
    if (!known) {
      setText(node, "--");
      node.className = "old";
      node.title = tr("it has not come yet");
      continue;
    }
    const [value, age] = known, old = age > (MAX_AGE[key] || 15) || !live;
    setText(node, key === "gear" && !value ? "–" : number(value, state.names[key][2]));
    node.className = `${old ? "old" : ""} ${WARN[key]?.(value) ? "warn" : ""}`.trim();
    node.title = tr("{s} s ago", {s: number(age, 0)});
  }
}
