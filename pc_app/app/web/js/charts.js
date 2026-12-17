// The small charts: one line each, all on the same time axis, with a common mouse marker.
import {byId, element, setText} from "./dom.js";
import {clock, number} from "./format.js";
import {tr} from "./i18n.js";

const AXIS = 4.2;                    // rem kept on the right for the limits
const GAP_S = 90;                    // a longer silence breaks the line
const MIN_SPAN = {volts: 1, boost: .2, soot_m: 1, fuel_rate: 1};      // the others: 10 units

let charts = {};                   // key -> {canvas, value}
let state = null, hover = null;      // hover: 0...1 along the time axis
let rem = 10, axis = 42;             // in pixels; they grow with the window (style.css)

function build(keys, names) {
  charts = {};
  byId("charts").replaceChildren();
  for (const key of keys) {
    const box = element("div", "chart"), head = element("div", "chart-head"), plot = element("div", "plot");
    const canvas = element("canvas"), value = element("b");
    canvas.setAttribute("role", "img");
    canvas.setAttribute("aria-label", tr("Chart: {name}", {name: names[key][0]}));
    canvas.onmousemove = e => {
      hover = Math.min(1, Math.max(0, e.offsetX / (canvas.clientWidth - axis)));
      drawAll();
    };
    canvas.onmouseleave = () => {
      hover = null;
      drawAll();
    };
    head.append(element("span", "", names[key][0]), value);
    plot.append(canvas);
    box.append(head, plot);
    byId("charts").append(box);
    charts[key] = {canvas, value};
  }
}

function limits(key, points) {
  let low = Infinity, high = -Infinity;
  for (const [, v] of points) {
    low = Math.min(low, v);
    high = Math.max(high, v);
  }
  const span = Math.max(high - low, MIN_SPAN[key] ?? 10), positive = low >= 0;
  low = (low + high - span) / 2;
  if (positive) low = Math.max(0, low);
  return [low, low + span];
}

function context(canvas) {
  const w = canvas.clientWidth, h = canvas.clientHeight, ratio = devicePixelRatio || 1;
  if (canvas.width !== Math.round(w * ratio) || canvas.height !== Math.round(h * ratio)) {
    canvas.width = Math.round(w * ratio);
    canvas.height = Math.round(h * ratio);
  }
  const g = canvas.getContext("2d");
  g.setTransform(ratio, 0, 0, ratio, 0, 0);
  g.clearRect(0, 0, w, h);
  return {g, w, h};
}

function draw(key, minutes) {
  const {canvas, value} = charts[key], points = state.charts[key] || [], [, unit, decimals] = state.names[key];
  const {g, w, h} = context(canvas);
  if (points.length < 2) return setText(value, "--");

  const css = getComputedStyle(document.documentElement), color = name => css.getPropertyValue(name);
  rem = parseFloat(css.fontSize);
  axis = AXIS * rem;
  const t1 = state.now, t0 = Math.max(points[0][0], t1 - 60 * minutes), [low, high] = limits(key, points);
  const x = t => (t - t0) / Math.max(1, t1 - t0) * (w - axis), y = v => h - .6 * rem - (v - low) / (high - low) * (h - 1.4 * rem);

  g.strokeStyle = color("--grid");
  g.fillStyle = color("--dim");
  g.font = `${1.1 * rem}px Segoe UI`;
  g.lineWidth = 1;
  for (const v of [low, high]) {
    g.beginPath();
    g.moveTo(0, y(v));
    g.lineTo(w - axis, y(v));
    g.stroke();
    g.fillText(number(v, high - low < 5 ? 1 : 0), w - axis + .4 * rem, y(v) + .4 * rem);
  }

  g.strokeStyle = g.fillStyle = color("--series");
  g.lineWidth = .2 * rem;
  g.lineJoin = "round";
  g.beginPath();
  let last = null;
  for (const [t, v] of points) {
    if (last === null || t - last > GAP_S) g.moveTo(x(t), y(v));
    else g.lineTo(x(t), y(v));
    last = t;
  }
  g.stroke();

  let shown = points[points.length - 1], when = "";
  if (hover !== null) {
    const t = t0 + hover * (t1 - t0);
    shown = points.reduce((best, p) => Math.abs(p[0] - t) < Math.abs(best[0] - t) ? p : best);
    when = clock(shown[0]) + "  ";
    g.beginPath();
    g.arc(x(shown[0]), y(shown[1]), .4 * rem, 0, 7);
    g.fill();
  }
  setText(value, `${when}${number(shown[1], decimals)} ${unit}`);
}

function drawAll() {
  const minutes = +byId("minutes").value;
  for (const key of Object.keys(charts)) draw(key, minutes);
}

/** rebuild: the language changed, so the names are written again. */
export function showCharts(newState, rebuild) {
  state = newState;
  if (rebuild || !Object.keys(charts).length) build(Object.keys(state.charts), state.names);
  drawAll();
}
