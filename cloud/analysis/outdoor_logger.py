#!/usr/bin/env python3
"""
SEHIN — Outdoor Data Collector, Filter, Multi-Day Summarizer & SOC Auditor
Zero external dependencies (pure Python 3 standard library).

Usage examples:
  1) Pull all historical readings stored in Firebase /log.json and analyze:
       python cloud/analysis/outdoor_logger.py --fetch-history

  2) Continuously log live readings from Firebase /live.json to CSV (append-only):
       python cloud/analysis/outdoor_logger.py --live --interval 30

  3) Filter, summarize & audit SOC accuracy on any existing raw CSV:
       python cloud/analysis/outdoor_logger.py --analyze cloud/analysis/data/sehin_raw.csv
"""

import argparse
import csv
import json
import os
import sys
import time
import urllib.request
from collections import defaultdict
from datetime import datetime

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_FB = "https://sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app"
DATA_DIR = os.path.join(HERE, "data")

CSV_FIELDS = [
    "iso_time",
    "epoch_s",
    "date",
    "time_of_day",
    "period",
    "power_source",
    "solar_v",
    "solar_ma",
    "solar_mw",
    "wind_v",
    "wind_ma",
    "wind_mw",
    "wind_raw_v",
    "batt_v",
    "batt_vmin",
    "batt_ma",
    "batt_state",
    "soc_pct",
    "soc_ocv_pct",
    "soc_ref11_pct",
    "soc_src",
    "coulomb_mah",
    "solar_mwh",
    "wind_mwh",
    "lux",
    "temp_c",
    "humidity_pct",
    "batt_temp_c",
    "raining",
    "tilt_deg",
    "sleep_tier",
    "wifi_stride",
    "faults",
]

# Firmware 5-point OCV curve (matches firmware/lib/core_logic/soc_model.cpp)
FW_OCV_TABLE = [(4.20, 100.0), (3.95, 75.0), (3.75, 50.0), (3.60, 25.0), (3.30, 0.0)]

# Higher-resolution standard 18650 resting OCV reference table (11 points) for cross-check
REF11_OCV_TABLE = [
    (4.20, 100.0),
    (4.10, 90.0),
    (4.00, 80.0),
    (3.92, 70.0),
    (3.85, 60.0),
    (3.80, 50.0),
    (3.74, 40.0),
    (3.68, 30.0),
    (3.60, 20.0),
    (3.50, 10.0),
    (3.30, 0.0),
]


def interp_ocv(v: float, tbl: list[tuple[float, float]]) -> float:
    if v >= tbl[0][0]:
        return 100.0
    if v <= tbl[-1][0]:
        return 0.0
    for i in range(len(tbl) - 1):
        vh, sh = tbl[i]
        vl, sl = tbl[i + 1]
        if vl <= v <= vh:
            return sl + ((v - vl) / (vh - vl)) * (sh - sl)
    return 50.0


def classify_period(hour: int) -> str:
    if 6 <= hour < 12:
        return "Morning"
    if 12 <= hour < 16:
        return "Afternoon"
    if 16 <= hour < 19:
        return "Evening"
    return "Night"


def http_get_json(url: str, timeout: int = 15):
    req = urllib.request.Request(url, method="GET")
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        raw = resp.read().decode("utf-8").strip()
        return json.loads(raw) if raw else None


def pkt_to_row(d: dict, fallback_epoch: int | None = None) -> dict:
    ts = d.get("ts") or 0
    srv = d.get("server_ts")
    if isinstance(srv, (int, float)) and srv > 1e12:
        epoch_s = int(srv / 1000)
    elif isinstance(ts, (int, float)) and ts > 1700000000:
        epoch_s = int(ts)
    else:
        epoch_s = int(fallback_epoch if fallback_epoch is not None else time.time())

    dt = datetime.fromtimestamp(epoch_s)
    sol = d.get("solar", {}) if isinstance(d.get("solar"), dict) else {}
    wnd = d.get("wind", {}) if isinstance(d.get("wind"), dict) else {}
    bat = d.get("battery", {}) if isinstance(d.get("battery"), dict) else {}
    env = d.get("environment", {}) if isinstance(d.get("environment"), dict) else {}
    hrv = d.get("harvesting", {}) if isinstance(d.get("harvesting"), dict) else {}
    faults = d.get("faults") or []

    b_v = float(bat.get("v", d.get("batt_v", 0.0)) or 0.0)
    b_ma = float(bat.get("ma", d.get("batt_ma", 0.0)) or 0.0)
    soc = float(bat.get("soc_pct", d.get("soc_pct", interp_ocv(b_v, FW_OCV_TABLE))) or 0.0)

    return {
        "iso_time": dt.strftime("%Y-%m-%d %H:%M:%S"),
        "epoch_s": epoch_s,
        "date": dt.strftime("%Y-%m-%d"),
        "time_of_day": dt.strftime("%H:%M:%S"),
        "period": classify_period(dt.hour),
        "power_source": d.get("power_source", "USB" if b_ma > -35 else "BATTERY"),
        "solar_v": round(float(sol.get("v", d.get("solar_v", 0.0)) or 0.0), 3),
        "solar_ma": round(float(sol.get("ma", d.get("solar_ma", 0.0)) or 0.0), 2),
        "solar_mw": round(float(sol.get("mw", d.get("solar_mw", 0.0)) or 0.0), 2),
        "wind_v": round(float(wnd.get("v", d.get("wind_v", 0.0)) or 0.0), 3),
        "wind_ma": round(float(wnd.get("ma", d.get("wind_ma", 0.0)) or 0.0), 2),
        "wind_mw": round(float(wnd.get("mw", d.get("wind_mw", 0.0)) or 0.0), 2),
        "wind_raw_v": round(float(wnd.get("raw_v", d.get("wind_raw_v", 0.0)) or 0.0), 3),
        "batt_v": round(b_v, 3),
        "batt_vmin": round(float(bat.get("v_min", b_v) or b_v), 3),
        "batt_ma": round(b_ma, 2),
        "batt_state": bat.get("state", "charging" if b_ma > 5 else ("discharging" if b_ma < -5 else "idle")),
        "soc_pct": round(soc, 2),
        "soc_ocv_pct": round(interp_ocv(b_v, FW_OCV_TABLE), 2),
        "soc_ref11_pct": round(interp_ocv(b_v, REF11_OCV_TABLE), 2),
        "soc_src": bat.get("soc_src", "OCV"),
        "coulomb_mah": round(float(bat.get("coulomb_mah", 0.0) or 0.0), 1),
        "solar_mwh": round(float(d.get("solar_mwh", 0.0) or 0.0), 2),
        "wind_mwh": round(float(d.get("wind_mwh", 0.0) or 0.0), 2),
        "lux": round(float(env.get("lux", d.get("lux", 0.0)) or 0.0), 1),
        "temp_c": round(float(env.get("temp_c", d.get("temp_c", 0.0)) or 0.0), 1),
        "humidity_pct": round(float(env.get("humidity_pct", d.get("humidity_pct", 0.0)) or 0.0), 1),
        "batt_temp_c": round(float(bat.get("temp_c", -127.0) if bat.get("temp_c") is not None else -127.0), 1),
        "raining": int(bool(env.get("raining", d.get("raining", False)))),
        "tilt_deg": round(float(hrv.get("elevation_deg", d.get("tilt_deg", 0.0)) or 0.0), 1),
        "sleep_tier": bat.get("sleep_tier", d.get("sleep_tier", "")),
        "wifi_stride": d.get("wifi_stride", 1),
        "faults": ";".join(str(x) for x in faults) if isinstance(faults, list) else str(faults),
    }


def write_csv(path: str, rows: list[dict], fields: list[str] = CSV_FIELDS) -> None:
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=fields)
        w.writeheader()
        for r in rows:
            w.writerow({k: r.get(k, "") for k in fields})


def analyze_csv(raw_csv: str, out_dir: str = DATA_DIR) -> None:
    os.makedirs(out_dir, exist_ok=True)
    with open(raw_csv, "r", encoding="utf-8") as f:
        raw_rows = list(csv.DictReader(f))

    clean_rows = []
    dropped_counts = defaultdict(int)
    seen_epochs = set()

    for r in raw_rows:
        try:
            ep = int(float(r.get("epoch_s", 0) or 0))
            bv = float(r.get("batt_v", 0) or 0)
            soc = float(r.get("soc_pct", 0) or 0)
            sol_mw = float(r.get("solar_mw", 0) or 0)
            wnd_mw = float(r.get("wind_mw", 0) or 0)
            hum = float(r.get("humidity_pct", 0) or 0)
        except ValueError:
            dropped_counts["PARSE_ERROR"] += 1
            continue

        if ep in seen_epochs:
            dropped_counts["DUPLICATE_TS"] += 1
            continue
        if bv < 1.50 or bv > 4.45:
            dropped_counts["INVALID_BATT_V"] += 1
            continue
        if soc < 0.0 or soc > 100.0:
            dropped_counts["INVALID_SOC"] += 1
            continue
        if sol_mw < 0 or sol_mw > 10000 or wnd_mw < 0 or wnd_mw > 5000:
            dropped_counts["POWER_SPIKE"] += 1
            continue
        if hum < 0 or hum > 100:
            r["humidity_pct"] = ""
        if float(r.get("batt_temp_c", -127) or -127) < -50:
            r["batt_temp_c"] = ""

        seen_epochs.add(ep)
        clean_rows.append(r)

    clean_rows.sort(key=lambda x: int(float(x["epoch_s"])))
    filtered_path = os.path.join(out_dir, "sehin_filtered.csv")
    write_csv(filtered_path, clean_rows, CSV_FIELDS)

    # Energy integration per Day and per (Date, Period) using trapezoidal rule (dt <= 3600 s cap)
    day_stats = defaultdict(lambda: {
        "samples": 0, "sol_mwh": 0.0, "wnd_mwh": 0.0, "peak_sol_mw": 0.0, "peak_wnd_mw": 0.0,
        "min_bv": 9.9, "max_bv": 0.0, "min_soc": 100.0, "max_soc": 0.0,
        "max_lux": 0.0, "temp_sum": 0.0, "hum_sum": 0.0, "hum_cnt": 0, "rain_samples": 0,
    })
    per_stats = defaultdict(lambda: {
        "samples": 0, "sol_mwh": 0.0, "wnd_mwh": 0.0, "sol_mw_sum": 0.0, "wnd_mw_sum": 0.0,
        "peak_sol_mw": 0.0, "lux_sum": 0.0, "temp_sum": 0.0, "batt_v_start": None, "batt_v_end": None,
        "soc_start": None, "soc_end": None,
    })

    rest_errors_fw = []
    rest_errors_ref11 = []
    sign_check_sun_pos = 0
    sign_check_sun_neg = 0

    for i, r in enumerate(clean_rows):
        dkey = r["date"]
        pkey = (r["date"], r["period"])
        sol_mw = float(r["solar_mw"])
        wnd_mw = float(r["wind_mw"])
        bv = float(r["batt_v"])
        bma = float(r["batt_ma"])
        soc = float(r["soc_pct"])
        lux = float(r["lux"])
        temp = float(r["temp_c"])

        ds = day_stats[dkey]
        ds["samples"] += 1
        ds["peak_sol_mw"] = max(ds["peak_sol_mw"], sol_mw)
        ds["peak_wnd_mw"] = max(ds["peak_wnd_mw"], wnd_mw)
        ds["min_bv"] = min(ds["min_bv"], bv)
        ds["max_bv"] = max(ds["max_bv"], bv)
        ds["min_soc"] = min(ds["min_soc"], soc)
        ds["max_soc"] = max(ds["max_soc"], soc)
        ds["max_lux"] = max(ds["max_lux"], lux)
        ds["temp_sum"] += temp
        if r.get("humidity_pct") != "":
            ds["hum_sum"] += float(r["humidity_pct"])
            ds["hum_cnt"] += 1
        if int(r.get("raining", 0) or 0) == 1:
            ds["rain_samples"] += 1

        ps = per_stats[pkey]
        ps["samples"] += 1
        ps["sol_mw_sum"] += sol_mw
        ps["wnd_mw_sum"] += wnd_mw
        ps["peak_sol_mw"] = max(ps["peak_sol_mw"], sol_mw)
        ps["lux_sum"] += lux
        ps["temp_sum"] += temp
        if ps["batt_v_start"] is None:
            ps["batt_v_start"] = bv
            ps["soc_start"] = soc
        ps["batt_v_end"] = bv
        ps["soc_end"] = soc

        if i > 0:
            prev = clean_rows[i - 1]
            dt_s = int(float(r["epoch_s"])) - int(float(prev["epoch_s"]))
            if 0 < dt_s <= 3600:
                dt_h = dt_s / 3600.0
                e_sol = 0.5 * (float(prev["solar_mw"]) + sol_mw) * dt_h
                e_wnd = 0.5 * (float(prev["wind_mw"]) + wnd_mw) * dt_h
                ds["sol_mwh"] += e_sol
                ds["wnd_mwh"] += e_wnd
                ps["sol_mwh"] += e_sol
                ps["wnd_mwh"] += e_wnd

        # SOC Audit: resting samples (|I_batt| < 15 mA)
        if abs(bma) < 15.0 and bv >= 3.25:
            fw_ocv = interp_ocv(bv, FW_OCV_TABLE)
            ref11 = interp_ocv(bv, REF11_OCV_TABLE)
            rest_errors_fw.append(soc - fw_ocv)
            rest_errors_ref11.append(soc - ref11)

        # Current sign sanity check under strong solar input (USB off)
        if sol_mw > 100.0 and r.get("power_source") != "USB":
            if bma > 0:
                sign_check_sun_pos += 1
            elif bma < -5.0:
                sign_check_sun_neg += 1

    # Write Daily Summary CSV
    daily_rows = []
    for dkey in sorted(day_stats.keys()):
        ds = day_stats[dkey]
        n = max(ds["samples"], 1)
        daily_rows.append({
            "date": dkey,
            "samples": ds["samples"],
            "solar_mwh": round(ds["sol_mwh"], 2),
            "wind_mwh": round(ds["wnd_mwh"], 2),
            "peak_solar_mw": round(ds["peak_sol_mw"], 1),
            "peak_wind_mw": round(ds["peak_wnd_mw"], 1),
            "min_batt_v": round(ds["min_bv"], 3),
            "max_batt_v": round(ds["max_bv"], 3),
            "min_soc_pct": round(ds["min_soc"], 1),
            "max_soc_pct": round(ds["max_soc"], 1),
            "max_lux": round(ds["max_lux"], 0),
            "avg_temp_c": round(ds["temp_sum"] / n, 1),
            "avg_hum_pct": round(ds["hum_sum"] / max(ds["hum_cnt"], 1), 1),
            "rain_samples": ds["rain_samples"],
        })
    daily_path = os.path.join(out_dir, "sehin_daily_summary.csv")
    if daily_rows:
        write_csv(daily_path, daily_rows, list(daily_rows[0].keys()))

    # Write Morning/Afternoon/Evening/Night Summary CSV
    period_order = {"Morning": 0, "Afternoon": 1, "Evening": 2, "Night": 3}
    per_rows = []
    for (dkey, period) in sorted(per_stats.keys(), key=lambda x: (x[0], period_order.get(x[1], 9))):
        ps = per_stats[(dkey, period)]
        n = max(ps["samples"], 1)
        per_rows.append({
            "date": dkey,
            "period": period,
            "samples": ps["samples"],
            "avg_solar_mw": round(ps["sol_mw_sum"] / n, 1),
            "peak_solar_mw": round(ps["peak_sol_mw"], 1),
            "solar_mwh": round(ps["sol_mwh"], 2),
            "avg_wind_mw": round(ps["wnd_mw_sum"] / n, 1),
            "wind_mwh": round(ps["wnd_mwh"], 2),
            "avg_lux": round(ps["lux_sum"] / n, 0),
            "avg_temp_c": round(ps["temp_sum"] / n, 1),
            "batt_v_start": ps["batt_v_start"],
            "batt_v_end": ps["batt_v_end"],
            "soc_start_pct": ps["soc_start"],
            "soc_end_pct": ps["soc_end"],
            "soc_delta_pct": round(ps["soc_end"] - ps["soc_start"], 2),
        })
    per_path = os.path.join(out_dir, "sehin_period_summary.csv")
    if per_rows:
        write_csv(per_path, per_rows, list(per_rows[0].keys()))

    # SOC Audit Report
    lines = [
        "=== SEHIN DATA FILTRATION & SOC RELIABILITY AUDIT ===",
        f"Raw rows read      : {len(raw_rows)}",
        f"Clean rows kept    : {len(clean_rows)}",
        f"Dropped by filter  : {dict(dropped_counts)}",
        "",
    ]
    if rest_errors_fw:
        mae_fw = sum(abs(e) for e in rest_errors_fw) / len(rest_errors_fw)
        bias_fw = sum(rest_errors_fw) / len(rest_errors_fw)
        mae_r11 = sum(abs(e) for e in rest_errors_ref11) / len(rest_errors_ref11)
        bias_r11 = sum(rest_errors_ref11) / len(rest_errors_ref11)
        lines += [
            f"Resting SOC Audit Samples (|I_batt| < 15 mA): {len(rest_errors_fw)}",
            f"  vs. Firmware 5-pt OCV curve  -> MAE = {mae_fw:.2f}%, Bias = {bias_fw:+.2f}%",
            f"  vs. Standard 11-pt 18650 OCV -> MAE = {mae_r11:.2f}%, Bias = {bias_r11:+.2f}%",
            "  Tip: For ground truth, rest battery 10 min (no load/charge), measure V with DMM,",
            "       compare against INA3221 Ch3 V (< 20 mV error), and run a full 3.5V -> 4.20V charge.",
        ]
    else:
        lines.append("Resting SOC Audit Samples (|I_batt| < 15 mA): 0 (collect resting samples to audit OCV accuracy)")

    if sign_check_sun_pos or sign_check_sun_neg:
        lines.append(
            f"\nCurrent Sign Check (Solar > 100 mW, Battery Mode): "
            f"positive(+)={sign_check_sun_pos}, negative(-)={sign_check_sun_neg}"
        )
        if sign_check_sun_neg > sign_check_sun_pos:
            lines.append("  [WARN] Check BATT_CURRENT_SIGN in firmware/include/config.h — charging appears negative!")

    audit_path = os.path.join(out_dir, "soc_audit_report.txt")
    with open(audit_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

    print("\n".join(lines))
    print(f"\nSaved:\n  - {filtered_path}\n  - {daily_path}\n  - {per_path}\n  - {audit_path}")


def fetch_history(fb_base: str, node_id: str, out_csv: str) -> None:
    url = f"{fb_base.rstrip('/')}/sehin/{node_id}/log.json"
    print(f"[FETCH] Downloading {url} ...")
    raw = http_get_json(url, timeout=25)
    if not raw or not isinstance(raw, dict):
        print("[WARN] No historical log records found in Firebase /log.json.")
        return
    rows = []
    for k, v in raw.items():
        if isinstance(v, dict):
            rows.append(pkt_to_row(v))
    rows.sort(key=lambda r: int(r["epoch_s"]))
    write_csv(out_csv, rows)
    print(f"[OK] Saved {len(rows)} raw rows to {out_csv}")
    analyze_csv(out_csv, os.path.dirname(os.path.abspath(out_csv)))


def live_log(fb_base: str, node_id: str, out_csv: str, interval_s: float) -> None:
    os.makedirs(os.path.dirname(os.path.abspath(out_csv)), exist_ok=True)
    exists = os.path.exists(out_csv)
    seen_sig = None
    url = f"{fb_base.rstrip('/')}/sehin/{node_id}/live.json"
    print(f"[LIVE] Polling {url} every {interval_s}s -> {out_csv} (Ctrl+C to stop)")
    try:
        with open(out_csv, "a", newline="", encoding="utf-8") as f:
            w = csv.DictWriter(f, fieldnames=CSV_FIELDS)
            if not exists:
                w.writeheader()
            while True:
                try:
                    d = http_get_json(url, timeout=10)
                    if isinstance(d, dict):
                        sig = f"{d.get('boot_count')}|{d.get('uptime_s')}|{d.get('server_ts')}|{d.get('battery', {}).get('v')}"
                        if sig != seen_sig:
                            seen_sig = sig
                            row = pkt_to_row(d)
                            w.writerow({k: row.get(k, "") for k in CSV_FIELDS})
                            f.flush()
                            print(
                                f"[{row['time_of_day']} {row['period']:9s}] "
                                f"SOL {row['solar_mw']:5.1f}mW | WND {row['wind_mw']:4.1f}mW | "
                                f"BAT {row['batt_v']:.3f}V {row['batt_ma']:+6.1f}mA {row['soc_pct']:5.1f}% ({row['soc_src']}) | "
                                f"LUX {row['lux']:.0f} T {row['temp_c']}C"
                            )
                except Exception as e:
                    print(f"[WARN] fetch failed: {e}", file=sys.stderr)
                time.sleep(interval_s)
    except KeyboardInterrupt:
        print("\n[LIVE] Stopped logging. Running filter + SOC audit...")
        analyze_csv(out_csv, os.path.dirname(os.path.abspath(out_csv)))


def main() -> None:
    parser = argparse.ArgumentParser(description="SEHIN Outdoor Logger, Filter & SOC Auditor")
    parser.add_argument("--firebase-url", default=DEFAULT_FB)
    parser.add_argument("--node-id", default="node01")
    parser.add_argument("--out", default=os.path.join(DATA_DIR, f"sehin_raw_{datetime.now().strftime('%Y%m%d')}.csv"))
    parser.add_argument("--fetch-history", action="store_true", help="Download /log.json and analyze")
    parser.add_argument("--live", action="store_true", help="Continuously append /live.json to CSV")
    parser.add_argument("--interval", type=float, default=30.0, help="Live poll interval in seconds")
    parser.add_argument("--analyze", help="Filter, summarize, and audit an existing raw CSV")
    args = parser.parse_args()

    if args.fetch_history:
        fetch_history(args.firebase_url, args.node_id, args.out)
    elif args.live:
        live_log(args.firebase_url, args.node_id, args.out, args.interval)
    elif args.analyze:
        analyze_csv(args.analyze, os.path.dirname(os.path.abspath(args.analyze)))
    else:
        parser.print_help()


if __name__ == "__main__":
    main()
