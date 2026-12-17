// The language of the page. The texts in the code and in index.html are in English; lang/ro.json
// has the Romanian ones, shared with the Python programs.
export const LANGUAGES = ["ro", "en"];

let current = "en", romanian = {};

export const language = () => current;

/** The text in the current language, with {name} replaced. */
export function tr(text, values = {}) {
  const found = current === "ro" ? romanian[text] ?? text : text;
  return found.replace(/\{(\w+)\}/g, (all, name) => values[name] ?? all);
}

// The fixed texts of index.html, as they were written there.
const fixed = [];

function remember(root) {
  const walker = document.createTreeWalker(root, NodeFilter.SHOW_TEXT);
  while (walker.nextNode()) {
    const node = walker.currentNode, text = node.data.trim();
    if (text) fixed.push([text, translated => { node.data = node.data.replace(node.data.trim(), () => translated); }]);
  }
  for (const name of ["placeholder", "aria-label", "title"])
    for (const e of root.querySelectorAll(`[${name}]`)) fixed.push([e.getAttribute(name), translated => e.setAttribute(name, translated)]);
}

/** Returns true when the language changed. */
export async function useLanguage(code) {
  if (code === current && fixed.length) return false;
  if (code === "ro" && !Object.keys(romanian).length) romanian = await (await fetch("/lang/ro.json")).json();
  if (!fixed.length) remember(document.body);
  current = code;
  document.documentElement.lang = code;
  for (const [text, write] of fixed) write(tr(text));
  return true;
}
