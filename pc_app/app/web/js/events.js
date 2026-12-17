// Lists of events. A list never scrolls: it shows as many as fit, newest first.
import {byId, element} from "./dom.js";
import {tr} from "./i18n.js";

const overflows = list => list.scrollHeight > list.clientHeight + 1 || list.scrollWidth > list.clientWidth + 1;

/** Puts in the list the events that fit, starting with number `start`; returns how many. */
function fill(list, events, start) {
  list.replaceChildren();
  let count = 0;
  for (const [time, kind, text] of events.slice(start)) {
    const item = element("li");
    item.append(element("time", "", time), element("span", kind === "info" ? "" : kind, text));
    list.append(item);
    if (count && overflows(list)) {
      item.remove();
      break;
    }
    count++;
  }
  return count;
}

// A list is written again only when its events, its place or its size changed.
const written = {};

function changed(list, file, events, start) {
  const key = [file, events.length, events[0], start, list.clientWidth, list.clientHeight].join("|");
  if (written[list.id] === key) return false;
  written[list.id] = key;
  return true;
}

export function showLatest(events, file) {
  const list = byId("latest");
  if (changed(list, file, events, 0)) fill(list, events, 0);
}

// The pages of the tab "Events": starts holds the first event of every page opened so far.
const page = {file: null, events: [], starts: [0], count: 0};

export function showAll(events, file) {
  const added = events.length - page.events.length;
  if (file !== page.file || added < 0) page.starts = [0];
  // New events come on top; an older page keeps showing the same ones.
  else page.starts = page.starts.map(start => start && start + added);
  page.file = file;
  page.events = events;
  render();
}

function render() {
  const list = byId("all-events"), {events, starts} = page, start = starts[starts.length - 1];
  if (changed(list, page.file, events, start)) page.count = fill(list, events, start);
  byId("page").textContent = events.length ? tr("{a}-{b} of {all}", {a: start + 1, b: start + page.count, all: events.length}) : tr("no event");
  byId("older").disabled = start + page.count >= events.length;
  byId("newer").disabled = starts.length < 2;
}

byId("older").onclick = () => {
  page.starts.push(page.starts[page.starts.length - 1] + page.count);
  render();
};
byId("newer").onclick = () => {
  page.starts.pop();
  render();
};
