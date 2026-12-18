// The tabs "Trip and engine" and "Capture".
import {byId, fillTable} from "./dom.js";
import {duration, number} from "./format.js";
import {tr} from "./i18n.js";

const GEARS = ["I", "II", "III", "IV", "V", "VI"];
const COMPARISONS = 8;               // the last ones; the older remain in "Events", as notes
const REFUSALS = 12;                 // kinds of refusal named; the others are only counted

function showComparisons(all) {
  const last = all.slice(-COMPARISONS);
  const title = all.length > COMPARISONS ? tr("the last {n} of {all}", {n: COMPARISONS, all: all.length}) : "";
  fillTable(byId("compare-table"), last.map(([time, name, car, ours, percent]) =>
    [`${time} ${name}`, number(car, 1), number(ours, 1), `${percent > 0 ? "+" : ""}${number(percent, 0)}%`]),
  last.length ? [title, tr("car"), tr("ours"), tr("difference")] : null);
}

export function showTrip(state) {
  const {km, litres, moving_s: seconds} = state.trip;
  fillTable(byId("trip-table"), [
    [tr("Distance"), `${number(km, 1)} km`],
    [tr("Time moving"), duration(seconds)],
    [tr("Average speed while moving"), seconds > 30 ? `${number(km / seconds * 3600, 0)} km/h` : "--"],
    [tr("Diesel, estimated"), `${number(litres, 2)} l`],
    [tr("Average consumption, estimated"), km > 1 ? `${number(litres / km * 100, 1)} l/100 km` : "--"],
  ]);
  fillTable(byId("gears"), state.gears.map(([gear, computed, readings, measured]) =>
    [GEARS[gear - 1], number(computed, 1), measured == null ? tr("not yet") : number(measured, 1), readings]),
  [tr("Gear"), tr("computed"), tr("measured"), tr("readings")]);
  showComparisons(state.comparisons);

  const engine = state.engine;                     // [part, result, explanation]
  fillTable(byId("engine"), engine.length ? engine.map(row => row.slice(0, 2)) : [[tr("not enough readings yet"), ""]],
    null, engine.map(row => row[2]));
}

function refusals(counts) {
  const all = Object.entries(counts).sort((a, b) => b[1] - a[1]);
  if (!all.length) return tr("none");
  const named = all.slice(0, REFUSALS).map(([what, times]) => `${what} x${times}`);
  if (all.length > REFUSALS) named.push(tr("{n} more kinds", {n: all.length - REFUSALS}));
  return named.join("; ");
}

// The car as the board (V13.9) told it; only on this computer. An older capture has one line, or nothing.
const GEARBOXES = {manual: () => tr("manual"), automatic: () => tr("automatic")};

function carRows(info) {
  const gearbox = GEARBOXES[info.gearbox]?.() ?? info.gearbox;
  return [[tr("Recognised car"), info.car_name ?? info.car], [tr("VIN"), info.vin], [tr("Engine code"), info.engine_code],
          [tr("Gearbox"), gearbox]].filter(([, value]) => value);
}

export function showCapture(state) {
  const {board, info} = state;
  fillTable(byId("link"), [
    [tr("File"), state.file || "--"],
    [tr("The board's program"), info.fw ?? "?"],
    [tr("The board's mode"), info.mode ?? "?"],
    ...carRows(info),
    [tr("CAN frames"), state.frames],
    [tr("The PC application"), state.version],
  ]);
  fillTable(byId("losses"), [
    [tr("Missing / bad, at the PC"), `${state.lost} / ${state.bad}`],
    [tr("Lost on CAN"), board.twai_lost ?? "?"],
    [tr("Lost on the way to the card"), board.sd_drop ?? "?"],
    [tr("Lost on the way to the PC"), board.usb_drop ?? "?"],
    [tr("Refusals from the ECU"), refusals(state.refusals)],
  ]);
}
