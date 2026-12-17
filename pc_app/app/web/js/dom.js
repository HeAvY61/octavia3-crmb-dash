// Small helpers for building the page.
export const byId = id => document.getElementById(id);

export function element(tag, className, text) {
  const e = document.createElement(tag);
  if (className) e.className = className;
  if (text != null) e.textContent = text;
  return e;
}

export function setText(node, text) {
  if (node.textContent !== text) node.textContent = text;
}

/** rows: arrays of cells; head: the cells of the first row, or nothing; titles: one per row. */
export function fillTable(table, rows, head, titles = []) {
  const line = (cells, tag) => {
    const tr = element("tr");
    tr.append(...cells.map(cell => element(tag, "", cell)));
    return tr;
  };
  const body = rows.map((cells, i) => {
    const tr = line(cells, "td");
    if (titles[i]) tr.title = titles[i];
    return tr;
  });
  table.replaceChildren(...(head ? [line(head, "th")] : []), ...body);
}
