#!/usr/bin/env python3
"""PvP Lab progress report: turns the PvP Coach session logs into one HTML page with a chart per skill, per day.

The Bedrock Forge PvP Coach module writes   <BedrockForgeCore mod dir>/logs/pvplab/YYYY-MM-DD.jsonl
Usage:   python report.py <that logs/pvplab folder> [out.html]
No packages needed (plain Python 3.9+, inline SVG charts).
"""
import json
import sys
from collections import defaultdict
from html import escape
from pathlib import Path

SKILLS = [
    # key, title, what "good" means, target %
    ("jr", "Jump reset (clean)", "jump within 1 tick of their hit", 60),
    ("hs", "Hit select", "countered their opener within 400 ms", 50),
    ("first", "First hit", "you landed the first hit of the exchange", 50),
    ("aim", "Aim on target", "crosshair on their hitbox while in range", 70),
    ("sweet", "Sweet spot", "crosshair on the sweet spot (neck level / legs when they're up / head when you're up)", 50),
    ("band", "Spacing", "hits landed from 2.4-3.0 blocks", 60),
    ("wtap", "W-tap after hits", "eased off W within 300 ms of your hit", 70),
    ("acc", "Swing accuracy", "swings that connected", 60),
    ("win", "Rounds won", "rounds you won against the bots", 50),
]


def load(folder: Path):
    days = {}
    for f in sorted(folder.glob("*.jsonl")):
        d = defaultdict(lambda: [0, 0])  # key -> [good, total]
        extra = {"bestCombo": 0, "rounds": 0, "sets": defaultdict(list), "levels": {}, "routines": 0, "streak": 0, "bench": None}
        for line in f.read_text(encoding="utf-8", errors="replace").splitlines():
            try:
                ev = json.loads(line)["ev"]
            except Exception:
                continue
            e = ev.get("e")
            if e == "kb" and ev.get("q") in ("clean", "late", "early"):
                d["jr"][1] += 1
                d["jr"][0] += ev["q"] == "clean"
            elif e == "round":
                extra["rounds"] += 1
                extra["bestCombo"] = max(extra["bestCombo"], ev.get("best", 0))
                d["hs"][0] += ev.get("hs", 0); d["hs"][1] += ev.get("hsTry", 0)
                d["first"][0] += ev.get("first", 0); d["first"][1] += ev.get("ex", 0)
                d["band"][0] += ev.get("inBand", 0); d["band"][1] += 100 if ev.get("dealt") else 0
                d["acc"][0] += ev.get("acc", 0); d["acc"][1] += 100
                d["win"][0] += 1 if ev.get("won") else 0; d["win"][1] += 1
            elif e == "aim":
                d["aim"][0] += ev.get("pct", 0); d["aim"][1] += 100
                if ev.get("sweet", -1) >= 0:
                    d["sweet"][0] += ev["sweet"]; d["sweet"][1] += 100
            elif e == "keys":
                d["wtap"][0] += ev.get("wtap", 0); d["wtap"][1] += ev.get("hitsW", 0)
            elif e == "set":
                extra["sets"][ev.get("kind", "?")].append(ev.get("pct", 0))
                extra["levels"][ev.get("kind", "?")] = ev.get("level", 1)
            elif e == "bench":
                extra["bench"] = ev.get("total")
            elif e == "routine" and ev.get("done"):
                extra["routines"] += 1
                extra["streak"] = ev.get("streak", 0)
        days[f.stem] = (d, extra)
    return days


def pct(gt):
    g, t = gt
    return round(100 * g / t) if t else None


def chart(points, target, w=360, h=120):
    """points: list of (label, value or None)"""
    pad = 24
    vals = [(i, v) for i, (_, v) in enumerate(points) if v is not None]
    n = max(1, len(points) - 1)
    X = lambda i: pad + (w - 2 * pad) * (i / n if len(points) > 1 else 0.5)
    Y = lambda v: h - pad - (h - 2 * pad) * v / 100
    out = [f'<svg viewBox="0 0 {w} {h}" width="{w}" height="{h}">']
    for g in (0, 50, 100):
        out.append(f'<line x1="{pad}" x2="{w-pad}" y1="{Y(g)}" y2="{Y(g)}" class="grid"/><text x="2" y="{Y(g)+3}" class="ax">{g}</text>')
    out.append(f'<line x1="{pad}" x2="{w-pad}" y1="{Y(target)}" y2="{Y(target)}" class="target"/>')
    if len(vals) > 1:
        out.append('<polyline class="line" points="' + " ".join(f"{X(i):.1f},{Y(v):.1f}" for i, v in vals) + '"/>')
    for i, v in vals:
        out.append(f'<circle cx="{X(i):.1f}" cy="{Y(v):.1f}" r="3.2" class="dot"><title>{escape(points[i][0])}: {v}%</title></circle>')
    if points:
        out.append(f'<text x="{pad}" y="{h-4}" class="ax">{escape(points[0][0][5:])}</text>')
        if len(points) > 1:
            out.append(f'<text x="{w-pad}" y="{h-4}" text-anchor="end" class="ax">{escape(points[-1][0][5:])}</text>')
    out.append("</svg>")
    return "".join(out)


def build(days):
    labels = list(days)
    cards = []
    for key, title, means, target in SKILLS:
        pts = [(day, pct(days[day][0][key])) for day in labels]
        have = [v for _, v in pts if v is not None]
        now = have[-1] if have else None
        first = have[0] if have else None
        delta = "" if now is None or first is None or len(have) < 2 else f'<span class="{"up" if now >= first else "down"}">{now - first:+d} since day 1</span>'
        cards.append(f'<div class="card"><h3>{escape(title)}</h3><div class="big">{"-" if now is None else str(now) + "%"} {delta}</div>'
                     f'<div class="means">{escape(means)} · dashed line = target {target}%</div>{chart(pts, target)}</div>')
    bpts = [(day, days[day][1]["bench"]) for day in labels]
    bh = [v for _, v in bpts if v is not None]
    if bh:
        d = f'<span class="{"up" if bh[-1] >= bh[0] else "down"}">{bh[-1] - bh[0]:+d} since your first test</span>' if len(bh) > 1 else ""
        cards.insert(0, f'<div class="card bench"><h3>Benchmark (no cues, same test every time)</h3><div class="big">{bh[-1]}/100 {d}</div>'
                        f'<div class="means">the honest number: best {max(bh)} · {len(bh)} test(s) · dashed line = 70</div>{chart(bpts, 70)}</div>')
    last = days[labels[-1]][1] if labels else None
    lv = ", ".join(f"{k} L{v}" for k, v in sorted(last["levels"].items())) if last and last["levels"] else "no drill sets yet"
    rows = []
    for day in reversed(labels):
        d, x = days[day]
        sets = "; ".join(f"{k} {'/'.join(str(p) for p in v)}%" for k, v in x["sets"].items()) or "-"
        rows.append(f"<tr><td>{day}</td><td>{x['rounds']}</td><td>{x['bestCombo']}</td><td>{x['routines']}</td><td>{escape(sets)}</td></tr>")
    return f"""<!DOCTYPE html><html><head><meta charset="utf-8"><title>PvP Lab progress</title><style>
body{{background:#0d0a14;color:#e9e4f5;font:14px/1.45 system-ui,Segoe UI,sans-serif;margin:24px}}
h1{{color:#c76bff;margin:0 0 4px}} .sub{{color:#9a90b0;margin-bottom:18px}}
.grid4{{display:grid;grid-template-columns:repeat(auto-fill,minmax(380px,1fr));gap:14px}}
.bench{{border-color:#c76bff}} .card{{background:#17121f;border:1px solid #2a2238;border-radius:10px;padding:12px 14px}}
.card h3{{margin:0;font-size:14px;color:#cfc4e6}} .big{{font-size:26px;font-weight:700;margin:2px 0}}
.means{{color:#8a809f;font-size:12px}} .up{{color:#6dff8c;font-size:13px}} .down{{color:#ff9e59;font-size:13px}}
svg .grid{{stroke:#2a2238}} svg .target{{stroke:#6dff8c;stroke-dasharray:4 4;opacity:.6}} svg .line{{fill:none;stroke:#c76bff;stroke-width:2}}
svg .dot{{fill:#e9e4f5}} svg .ax{{fill:#7d7393;font-size:9px}}
table{{border-collapse:collapse;margin-top:18px;width:100%}} td,th{{border-bottom:1px solid #2a2238;padding:6px 8px;text-align:left}} th{{color:#9a90b0;font-weight:600}}
</style></head><body><h1>PvP Lab progress</h1>
<div class="sub">{len(labels)} practice day(s) · current drill levels: {escape(lv)}{f" · routine streak {last['streak']}" if last and last['streak'] else ""}</div>
<div class="grid4">{''.join(cards)}</div>
<table><tr><th>Day</th><th>Rounds</th><th>Best combo</th><th>Routines</th><th>Drill sets (score per set)</th></tr>{''.join(rows)}</table>
</body></html>"""


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(1)
    folder = Path(sys.argv[1])
    out = Path(sys.argv[2]) if len(sys.argv) > 2 else folder / "progress.html"
    days = load(folder)
    if not days:
        print("No .jsonl logs in", folder)
        sys.exit(1)
    out.write_text(build(days), encoding="utf-8")
    print("Wrote", out)


if __name__ == "__main__":
    main()
