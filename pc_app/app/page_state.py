"""What the live page receives: one model, with its texts in the current language.

Used for the capture being written now (follower.py) and for an old one played again (playback.py).
"""
import can_format as cf
import i18n
from app_info import VERSION
from decode import RATIOS, VALUES
from i18n import tr

EVENTS_MAX = 2000           # how many reach the page; it shows them in parts
CHART_POINTS = 600
CHARTS = ("rpm", "speed", "coolant", "oil", "egt1", "egt3", "egt4", "dpf_raw", "soot_m", "fuel_rate", "boost", "volts")


def clock(t):
    return cf.to_time(t)[11:19]


def _chart(points, since):
    chosen = []
    for t, v in reversed(points):
        if t <= since:
            break
        chosen.append((round(t, 1), round(v, 2)))
    chosen.reverse()
    return chosen[::len(chosen) // CHART_POINTS + 1]


def _gears(measured):
    rows = []
    for gear, ratio in enumerate(RATIOS, 1):
        n, total = measured.get(gear, (0, 0.0))
        rows.append([gear, round(ratio, 1), n, round(total / n, 1) if n else None])
    return rows


def page_state(m, file, age, minutes):
    """m: the model; file: the name shown; age: seconds since something was read."""
    now = m.now or 0
    return {
        "version": VERSION, "language": i18n.language(), "file": file, "now": now, "age": age, "connected": m.connected,
        "names": {k: [tr(name), unit, decimals] for k, (name, unit, decimals) in VALUES.items()},
        "values": {k: [round(v, 3), round(max(0, now - t), 1)] for k, (v, t) in m.values.items() if k in VALUES},
        "charts": {k: _chart(m.history.get(k, ()), now - minutes * 60) for k in CHARTS},
        "events": [[clock(t), kind, str(text)] for t, kind, text in m.events[-EVENTS_MAX:]][::-1],
        "running": m.running, "regen": m.regen,
        "regen_s": int(now - m.regen_since[0]) if m.regen and m.regen_since else None,
        "engine": m.engine.summary(),
        "comparisons": [[clock(t), tr(name), *x] for t, name, *x in m.comparisons],
        "frames": m.frames, "bad": m.bad, "lost": m.lost, "board": m.board, "info": m.info,
        "refusals": {tr("{service}, code {code}", service="%02X" % s, code="%02X" % c): n for (s, c), n in m.refusals.items()},
        "trip": {"km": round(m.km, 2), "litres": round(m.litres, 2), "moving_s": int(m.moving_s)},
        "gears": _gears(m.gears.measured), "playback": None}
