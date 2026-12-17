"""The HTML page of a report: one file, without anything from the Internet."""
import html
import json
from collections import defaultdict

import i18n
from i18n import tr
from report_data import short_number

ROWS_MAX = 1500

CSS = """
:root{--bg:#fcfcfb;--text:#0b0b0b;--dim:#52514e;--line:#e1e0d9;--series:#2a78d6;--warn:#8a5a00;--band:#f3f2ee}
@media(prefers-color-scheme:dark){:root{--bg:#1a1a19;--text:#fff;--dim:#c3c2b7;--line:#3a3a37;--series:#3987e5;--warn:#fab219;--band:#242423}}
body{font:15px/1.45 system-ui,"Segoe UI",sans-serif;background:var(--bg);color:var(--text);margin:24px auto;max-width:1280px;padding:0 16px}
h1{font-size:24px;margin:0 0 4px}h2{font-size:18px;margin:32px 0 8px}p{margin:6px 0;max-width:90ch}.dim{color:var(--dim)}
.warn{color:var(--warn);font-weight:600}.table{overflow-x:auto}table{border-collapse:collapse;font-size:13px}
th,td{text-align:left;padding:4px 10px 4px 0;border-bottom:1px solid var(--line);vertical-align:top;overflow-wrap:anywhere}
th{color:var(--dim);font-weight:600;overflow-wrap:normal}td.n{text-align:right;font-variant-numeric:tabular-nums;white-space:nowrap}
tr:hover td{background:var(--band)}a{color:var(--series)}nav a{margin-right:14px}
.charts{display:grid;grid-template-columns:repeat(auto-fill,minmax(380px,1fr));gap:20px}.charts h3{font-size:14px;margin:0}.charts svg{width:100%;height:auto;display:block}
.charts .v{height:20px;font-size:13px;color:var(--dim)}
"""
JS = """
document.querySelectorAll('svg[data-p]').forEach(function(s){var p=JSON.parse(s.dataset.p),v=s.parentNode.querySelector('.v'),i0=v.textContent,
c=s.querySelector('.c');s.addEventListener('pointermove',function(e){var r=s.getBoundingClientRect(),x=(e.clientX-r.left)*400/r.width,b=p[0];
p.forEach(function(q){if(Math.abs(q[0]-x)<Math.abs(b[0]-x))b=q});c.setAttribute('cx',b[0]);c.setAttribute('cy',b[1]);c.style.display='';
v.textContent=b[2]+'   '+b[3]});s.addEventListener('pointerleave',function(){c.style.display='none';v.textContent=i0})});
"""


def esc(x):
    return html.escape(str(x), quote=True)


class Page:
    def __init__(self, title):
        self.title, self.body, self.contents = title, [], []

    def heading(self, text):
        n = "s%d" % len(self.contents)
        self.contents.append((n, text))
        self.body.append("<h2 id=%s>%s</h2>" % (n, esc(text)))

    def text(self, text, style=""):
        """style: "dim" for explanations, "warn" for problems."""
        self.body.append("<p class='%s'>%s</p>" % (style, esc(text)))

    def table(self, header, rows, total=None, file=""):
        """The cells are escaped here; numbers are aligned to the right."""
        rows = list(rows)
        if not rows:
            return self.text(tr("Nothing to show."), "dim")
        out = ["<div class=table><table><tr>", *("<th>%s</th>" % esc(a) for a in header), "</tr>"]
        for row in rows[:ROWS_MAX]:
            out.append("<tr>" + "".join(
                "<td class=n>%s</td>" % esc(short_number(c)) if isinstance(c, (int, float)) else "<td>%s</td>" % esc("" if c is None else c)
                for c in row) + "</tr>")
        out.append("</table></div>")
        self.body.append("".join(out))
        shown, total = min(len(rows), ROWS_MAX), total or len(rows)
        if total > shown:
            self.text(tr("There are {total} rows; here the first {shown}. All of them: {file}", total=total, shown=shown, file=file), "dim")

    def charts(self, charts):
        self.body.append("<div class=charts>%s</div>" % "".join(charts) if charts else
                         "<p class=dim>%s</p>" % esc(tr("No value that changes.")))

    def write(self, path):
        nav = "<nav>" + "".join("<a href='#%s'>%s</a>" % (n, esc(t)) for n, t in self.contents) + "</nav>"
        with open(path, "w", encoding="utf-8") as f:
            f.write("<!DOCTYPE html><html lang=%s><head><meta charset=utf-8>"
                    "<meta http-equiv=Content-Security-Policy content=\"default-src 'none';style-src 'unsafe-inline';script-src 'unsafe-inline'\">"
                    "<meta name=viewport content='width=device-width'><title>%s</title><style>%s</style></head><body><h1>%s</h1>%s%s"
                    "<script>%s</script></body></html>" % (i18n.language(), esc(self.title), CSS, esc(self.title), nav, "".join(self.body), JS))


def _thin_out(points, t0, t1):
    """At most 300 points: the lowest and the highest of every slice, so that the peaks remain."""
    if len(points) <= 300:
        return points
    slices = defaultdict(list)
    for p in points:
        slices[int((p[0] - t0) / (t1 - t0 or 1) * 149.99)].append(p)
    return sorted({q for s in slices.values() for q in (min(s, key=lambda p: p[1]), max(s, key=lambda p: p[1]))})


def _pieces(points):
    """The line is broken where the value was not read for a long time."""
    steps = sorted(b[0] - a[0] for a, b in zip(points, points[1:]))
    limit = max(5, 10 * steps[len(steps) // 2])
    pieces, current = [], [points[0]]
    for a, b in zip(points, points[1:]):
        if b[0] - a[0] > limit:
            pieces.append(current)
            current = []
        current.append(b)
    return pieces + [current]


def chart(title, subtitle, points, clock):
    """points: [(time, value)] -> one series, one axis; the value is shown when the mouse passes over it."""
    t0, t1 = points[0][0], points[-1][0]
    low, high = min(p[1] for p in points), max(p[1] for p in points)
    points = _thin_out(points, t0, t1)

    def x(t):
        return round(4 + 392 * (t - t0) / (t1 - t0 or 1), 1)

    def y(v):
        return round(92 - 82 * (v - low) / (high - low or 1), 1)

    drawn = "".join(
        "<polyline points='%s' fill=none stroke='var(--series)' stroke-width=2 stroke-linejoin=round />" % " ".join(
            "%s,%s" % (x(t), y(v)) for t, v in piece) if len(piece) > 1 else
        "<circle cx=%s cy=%s r=3 fill='var(--series)' />" % (x(piece[0][0]), y(piece[0][1])) for piece in _pieces(points))
    data = json.dumps([[x(t), y(v), clock(t), short_number(float(v))] for t, v in points])
    limits = tr("{what}; min {low}, max {high}", what=subtitle, low=short_number(float(low)), high=short_number(float(high)))
    return ("<div><h3>%s</h3><div class=v>%s</div><svg viewBox='0 0 400 112' role=img aria-label='%s' data-p='%s'>"
            "<line x1=4 x2=396 y1=96 y2=96 stroke='var(--line)'/>%s"
            "<circle class=c r=4 fill='var(--series)' stroke='var(--bg)' stroke-width=2 style='display:none'/>"
            "<text x=4 y=109 font-size=10 fill='var(--dim)'>%s</text><text x=396 y=109 font-size=10 text-anchor=end fill='var(--dim)'>%s</text>"
            "</svg></div>") % (esc(title), esc(limits), esc(title), esc(data), drawn, esc(clock(t0)), esc(clock(t1)))
