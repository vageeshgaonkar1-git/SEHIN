#!/usr/bin/env python3
"""
SEHIN — Outdoor Results Visualizer (Zero External Dependencies)
Reads sehin_filtered.csv + sehin_daily_summary.csv + sehin_period_summary.csv
and generates a clean, printable HTML/SVG chart dashboard ready for screenshots
in the final BUE586 report and presentation.

Charts generated:
  1. Single-Day Profile (with Morning / Afternoon / Evening shaded bands):
       - Solar Power (mW) & Wind Power (mW)
       - Battery Voltage (V) & Reported SOC (%) vs. 11-pt Resting OCV SOC (%)
       - Illuminance (lux) & Ambient Temperature (°C)
  2. Multi-Day Energy Comparison:
       - Daily Solar mWh, Wind mWh, Peak Solar mW, Min/Max Battery Voltage
  3. Period Summary Table (Morning / Afternoon / Evening / Night)
"""

import argparse
import csv
import html
import os

HERE = os.path.dirname(os.path.abspath(__file__))
DATA_DIR = os.path.join(HERE, "data")


def svg_line_chart(title: str, series_list: list[dict], y_label: str, width: int = 860, height: int = 250, bands: list[tuple[float, float, str, str]] | None = None) -> str:
    pad_l, pad_r, pad_t, pad_b = 58, 20, 32, 36
    pw = width - pad_l - pad_r
    ph = height - pad_t - pad_b

    xs = [p[0] for s in series_list for p in s["points"]]
    ys = [p[1] for s in series_list for p in s["points"]]
    if not xs or not ys:
        return f"<div class='card'><h3>{html.escape(title)}</h3><p>No data available.</p></div>"

    xmin, xmax = min(xs), max(xs)
    if xmax == xmin:
        xmax = xmin + 1
    ymin, ymax = min(ys), max(ys)
    if ymax == ymin:
        ymax = ymin + 1
    else:
        margin = 0.08 * (ymax - ymin)
        ymin = ymin - margin if min(ys) < 0 else max(0.0, ymin - margin)
        ymax = ymax + margin

    def sx(x):
        return pad_l + (x - xmin) / (xmax - xmin) * pw

    def sy(y):
        return pad_t + ph - (y - ymin) / (ymax - ymin) * ph

    out = [f'<svg viewBox="0 0 {width} {height}" class="chart">']
    out.append(f'<text x="{pad_l}" y="20" class="title">{html.escape(title)}</text>')

    # Shaded time-of-day bands (Morning / Afternoon / Evening)
    if bands:
        for b0, b1, color, label in bands:
            c0, c1 = max(b0, xmin), min(b1, xmax)
            if c1 > c0:
                x0, x1 = sx(c0), sx(c1)
                out.append(f'<rect x="{x0:.1f}" y="{pad_t}" width="{x1-x0:.1f}" height="{ph}" fill="{color}" opacity="0.38"/>')
                out.append(f'<text x="{(x0+x1)/2:.1f}" y="{pad_t+13}" text-anchor="middle" class="band-lbl">{html.escape(label)}</text>')

    # Horizontal grid + Y ticks
    for i in range(5):
        yv = ymin + (ymax - ymin) * i / 4.0
        yy = sy(yv)
        out.append(f'<line x1="{pad_l}" y1="{yy:.1f}" x2="{width-pad_r}" y2="{yy:.1f}" stroke="#cbd5e1" stroke-dasharray="3,3"/>')
        out.append(f'<text x="{pad_l-8}" y="{yy+4:.1f}" text-anchor="end" class="tick">{yv:.1f}</text>')

    # X ticks (hours)
    step = max(1, int(round((xmax - xmin) / 6)))
    t = int(xmin)
    while t <= int(xmax) + 1:
        if xmin <= t <= xmax:
            xx = sx(t)
            out.append(f'<text x="{xx:.1f}" y="{height-12}" text-anchor="middle" class="tick">{t:02d}:00</text>')
        t += step

    out.append(f'<text x="14" y="{pad_t+ph/2:.1f}" transform="rotate(-90, 14, {pad_t+ph/2:.1f})" text-anchor="middle" class="tick">{html.escape(y_label)}</text>')
    out.append(f'<rect x="{pad_l}" y="{pad_t}" width="{pw}" height="{ph}" fill="none" stroke="#64748b"/>')

    lx = width - pad_r
    for s in reversed(series_list):
        pts = " ".join(f"{sx(x):.1f},{sy(y):.1f}" for x, y in s["points"])
        dash = f'stroke-dasharray="{s["dash"]}"' if s.get("dash") else ""
        out.append(f'<polyline fill="none" stroke="{s["color"]}" stroke-width="2.2" {dash} points="{pts}"/>')
        label = s["name"]
        tw = len(label) * 6.5 + 22
        lx -= tw
        out.append(f'<line x1="{lx:.1f}" y1="15" x2="{lx+14:.1f}" y2="15" stroke="{s["color"]}" stroke-width="2.5" {dash}/>')
        out.append(f'<text x="{lx+18:.1f}" y="19" class="legend">{html.escape(label)}</text>')

    out.append("</svg>")
    return "\n".join(out)


def svg_bar_chart(title: str, labels: list[str], values_a: list[float], name_a: str, values_b: list[float] | None = None, name_b: str = "", y_label: str = "mWh", width: int = 860, height: int = 240) -> str:
    pad_l, pad_r, pad_t, pad_b = 58, 20, 32, 42
    pw = width - pad_l - pad_r
    ph = height - pad_t - pad_b
    all_v = list(values_a) + (list(values_b) if values_b else [])
    if not labels or not all_v:
        return f"<div class='card'><h3>{html.escape(title)}</h3><p>No data available.</p></div>"
    ymax = max(all_v) * 1.15 if max(all_v) > 0 else 10.0

    def sy(y):
        return pad_t + ph - (y / ymax) * ph

    out = [f'<svg viewBox="0 0 {width} {height}" class="chart">']
    out.append(f'<text x="{pad_l}" y="20" class="title">{html.escape(title)}</text>')
    for i in range(5):
        yv = ymax * i / 4.0
        yy = sy(yv)
        out.append(f'<line x1="{pad_l}" y1="{yy:.1f}" x2="{width-pad_r}" y2="{yy:.1f}" stroke="#cbd5e1" stroke-dasharray="3,3"/>')
        out.append(f'<text x="{pad_l-8}" y="{yy+4:.1f}" text-anchor="end" class="tick">{yv:.0f}</text>')

    n = len(labels)
    slot = pw / n
    bw = min(38, slot * (0.34 if values_b else 0.52))
    for i, lbl in enumerate(labels):
        cx = pad_l + slot * (i + 0.5)
        ya = sy(values_a[i])
        xa = cx - bw - 2 if values_b else cx - bw / 2
        out.append(f'<rect x="{xa:.1f}" y="{ya:.1f}" width="{bw:.1f}" height="{pad_t+ph-ya:.1f}" fill="#0f766e"/>')
        out.append(f'<text x="{xa+bw/2:.1f}" y="{ya-4:.1f}" text-anchor="middle" class="tick">{values_a[i]:.0f}</text>')
        if values_b:
            yb = sy(values_b[i])
            xb = cx + 2
            out.append(f'<rect x="{xb:.1f}" y="{yb:.1f}" width="{bw:.1f}" height="{pad_t+ph-yb:.1f}" fill="#0369a1"/>')
            out.append(f'<text x="{xb+bw/2:.1f}" y="{yb-4:.1f}" text-anchor="middle" class="tick">{values_b[i]:.0f}</text>')
        out.append(f'<text x="{cx:.1f}" y="{height-16}" text-anchor="middle" class="tick">{html.escape(lbl)}</text>')

    out.append(f'<rect x="{pad_l}" y="{pad_t}" width="{pw}" height="{ph}" fill="none" stroke="#64748b"/>')
    out.append(f'<text x="14" y="{pad_t+ph/2:.1f}" transform="rotate(-90, 14, {pad_t+ph/2:.1f})" text-anchor="middle" class="tick">{html.escape(y_label)}</text>')
    lx = width - pad_r - 120
    out.append(f'<rect x="{lx}" y="8" width="12" height="10" fill="#0f766e"/><text x="{lx+16}" y="17" class="legend">{html.escape(name_a)}</text>')
    if values_b:
        lx2 = lx - 110
        out.append(f'<rect x="{lx2}" y="8" width="12" height="10" fill="#0369a1"/><text x="{lx2+16}" y="17" class="legend">{html.escape(name_b)}</text>')
    out.append("</svg>")
    return "\n".join(out)


def generate_html(filtered_csv: str, out_html: str, day: str | None = None) -> None:
    with open(filtered_csv, "r", encoding="utf-8") as f:
        rows = list(csv.DictReader(f))
    if not rows:
        print("[WARN] Filtered CSV is empty.")
        return

    dates = sorted({r["date"] for r in rows})
    target_day = day if (day and day in dates) else dates[-1]
    day_rows = [r for r in rows if r["date"] == target_day]

    def hr_of(r):
        h, m, s = [int(x) for x in r["time_of_day"].split(":")]
        return h + m / 60.0 + s / 3600.0

    bands = [
        (6.0, 12.0, "#fef9c3", "Morning (06–12)"),
        (12.0, 16.0, "#ffedd5", "Afternoon (12–16)"),
        (16.0, 19.0, "#e0e7ff", "Evening (16–19)"),
    ]

    p_chart = svg_line_chart(
        f"Power Generation Profile — {target_day}",
        [
            {"name": "Solar mW", "color": "#d97706", "points": [(hr_of(r), float(r["solar_mw"])) for r in day_rows]},
            {"name": "Wind mW", "color": "#0284c7", "points": [(hr_of(r), float(r["wind_mw"])) for r in day_rows]},
        ],
        "Power (mW)",
        bands=bands,
    )
    b_chart = svg_line_chart(
        f"Battery Voltage & SOC Verification — {target_day}",
        [
            {"name": "Battery V (×20)", "color": "#0f172a", "points": [(hr_of(r), float(r["batt_v"]) * 20.0) for r in day_rows]},
            {"name": "Reported SOC %", "color": "#16a34a", "points": [(hr_of(r), float(r["soc_pct"])) for r in day_rows]},
            {"name": "11-pt OCV Ref %", "color": "#dc2626", "dash": "5,4", "points": [(hr_of(r), float(r["soc_ref11_pct"])) for r in day_rows]},
        ],
        "SOC % / V×20",
        bands=bands,
    )
    e_chart = svg_line_chart(
        f"Outdoor Weather Conditions — {target_day}",
        [
            {"name": "Ambient Temp (°C)", "color": "#ea580c", "points": [(hr_of(r), float(r["temp_c"])) for r in day_rows]},
            {"name": "Lux (÷1000)", "color": "#eab308", "points": [(hr_of(r), float(r["lux"]) / 1000.0) for r in day_rows]},
        ],
        "°C / klux",
        bands=bands,
    )

    data_dir = os.path.dirname(os.path.abspath(filtered_csv))
    daily_csv = os.path.join(data_dir, "sehin_daily_summary.csv")
    daily_html = ""
    if os.path.exists(daily_csv):
        with open(daily_csv, "r", encoding="utf-8") as f:
            drows = list(csv.DictReader(f))
        if drows:
            daily_html = svg_bar_chart(
                "Multi-Day Harvested Energy Comparison (Filtered)",
                [d["date"] for d in drows],
                [float(d["solar_mwh"]) for d in drows],
                "Solar mWh",
                [float(d["wind_mwh"]) for d in drows],
                "Wind mWh",
                "Energy (mWh)",
            )

    period_csv = os.path.join(data_dir, "sehin_period_summary.csv")
    ptable_rows = []
    if os.path.exists(period_csv):
        with open(period_csv, "r", encoding="utf-8") as f:
            for pr in csv.DictReader(f):
                ptable_rows.append(
                    "<tr>" + "".join(f"<td>{html.escape(str(pr.get(k, '')))}</td>" for k in [
                        "date", "period", "samples", "avg_solar_mw", "peak_solar_mw",
                        "solar_mwh", "wind_mwh", "avg_lux", "avg_temp_c", "batt_v_start", "batt_v_end", "soc_delta_pct"
                    ]) + "</tr>"
                )

    audit_txt = ""
    audit_p = os.path.join(data_dir, "soc_audit_report.txt")
    if os.path.exists(audit_p):
        audit_txt = html.escape(open(audit_p, encoding="utf-8").read())

    doc_html = f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8"/>
<title>SEHIN Outdoor Analysis Report ({html.escape(target_day)})</title>
<style>
  body {{ font-family: 'Times New Roman', serif; margin: 24px auto; max-width: 920px; color: #0f172a; background: #fff; }}
  h1 {{ margin-bottom: 4px; }} .sub {{ color: #475569; margin-bottom: 18px; }}
  .chart {{ width: 100%; border: 1px solid #cbd5e1; margin: 14px 0; background: #fff; }}
  .title {{ font-size: 14px; font-weight: bold; fill: #0f172a; }}
  .tick {{ font-size: 10px; fill: #334155; }}
  .legend {{ font-size: 10.5px; fill: #0f172a; }}
  .band-lbl {{ font-size: 9.5px; fill: #475569; font-weight: bold; }}
  table {{ width: 100%; border-collapse: collapse; margin-top: 12px; font-size: 12px; }}
  th, td {{ border: 1px solid #000; padding: 5px 6px; text-align: center; }}
  pre {{ background: #f8fafc; border: 1px solid #cbd5e1; padding: 12px; font-size: 12px; overflow-x: auto; }}
</style>
</head>
<body>
  <h1>SEHIN — Outdoor Energy Harvesting &amp; SOC Verification Charts</h1>
  <div class="sub">Filtered Day View: <b>{html.escape(target_day)}</b> · Available Days: {html.escape(', '.join(dates))} · Print via Ctrl+P for clean report figures</div>
  {p_chart}
  {b_chart}
  {e_chart}
  {daily_html}
  <h2>Morning / Afternoon / Evening / Night Summary</h2>
  <table>
    <tr><th>Date</th><th>Period</th><th>Samples</th><th>Avg Sol mW</th><th>Peak Sol mW</th><th>Sol mWh</th><th>Wnd mWh</th><th>Avg Lux</th><th>Avg °C</th><th>V Start</th><th>V End</th><th>ΔSOC %</th></tr>
    {''.join(ptable_rows) if ptable_rows else '<tr><td colspan="12">No period summary generated yet.</td></tr>'}
  </table>
  <h2>Data Filtration &amp; SOC Audit</h2>
  <pre>{audit_txt}</pre>
</body>
</html>
"""
    os.makedirs(os.path.dirname(os.path.abspath(out_html)), exist_ok=True)
    with open(out_html, "w", encoding="utf-8") as f:
        f.write(doc_html)
    print(f"[OK] Generated outdoor charts: {out_html}")


def main() -> None:
    parser = argparse.ArgumentParser(description="SEHIN Outdoor Chart Generator")
    parser.add_argument("--csv", default=os.path.join(DATA_DIR, "sehin_filtered.csv"))
    parser.add_argument("--day", default=None, help="YYYY-MM-DD day to highlight in single-day profile")
    parser.add_argument("--out", default=os.path.join(DATA_DIR, "sehin_outdoor_charts.html"))
    args = parser.parse_args()
    generate_html(args.csv, args.out, args.day)


if __name__ == "__main__":
    main()
