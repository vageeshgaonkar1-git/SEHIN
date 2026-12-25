#!/usr/bin/env python3
"""
SEHIN — Zero-Hardware Mock Telemetry Simulator
Generates realistic SEHIN unified v2 telemetry JSON packets matching
cloud/schema/telemetry_schema.json and cloud/dashboard/index.html.

Usage:
  python3 simulation/mock_telemetry.py --scenario midday --count 10
  python3 simulation/mock_telemetry.py --scenario rain --firebase-url https://sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app
"""

import argparse
import json
import random
import time
import urllib.request

SCENARIOS = {
    "midday": {
        "s_v": 3.97, "s_ma": 54.0, "w_v": 4.18, "w_ma": 5.6, "w_raw": 4.51,
        "b_v": 3.904, "b_ma": 48.4, "soc": 78.0, "tier": 2, "mode": "NORMAL",
        "lux": 24500.0, "rain": False, "env_t": 28.6, "env_rh": 48.0,
        "rpm": 840, "az": 105, "el": 62, "temp_c": 29.4, "faults": []
    },
    "windy": {
        "s_v": 3.42, "s_ma": 14.5, "w_v": 4.82, "w_ma": 27.0, "w_raw": 4.95,
        "b_v": 3.792, "b_ma": 21.5, "soc": 61.0, "tier": 2, "mode": "NORMAL",
        "lux": 4200.0, "rain": False, "env_t": 24.8, "env_rh": 62.0,
        "rpm": 1620, "az": 96, "el": 54, "temp_c": 26.8, "faults": []
    },
    "rain": {
        "s_v": 2.10, "s_ma": 2.0, "w_v": 4.30, "w_ma": 15.0, "w_raw": 4.60,
        "b_v": 3.745, "b_ma": -4.2, "soc": 49.0, "tier": 3, "mode": "ECO",
        "lux": 850.0, "rain": True, "env_t": 21.4, "env_rh": 88.0,
        "rpm": 1180, "az": 90, "el": 90, "temp_c": 24.5, "faults": []
    },
    "lowsoc": {
        "s_v": 0.40, "s_ma": 0.0, "w_v": 0.28, "w_ma": 0.0, "w_raw": 1.15,
        "b_v": 3.440, "b_ma": -8.5, "soc": 12.0, "tier": 5, "mode": "CRITICAL",
        "lux": 12.0, "rain": False, "env_t": 22.0, "env_rh": 71.0,
        "rpm": 0, "az": 90, "el": 45, "temp_c": 25.1, "faults": ["LOW_SOC"]
    },
}


def build_packet(sc_name: str, boot_count: int, solar_mwh: float, wind_mwh: float, uptime_s: int) -> dict:
    base = SCENARIOS[sc_name]
    s_v = round(max(0.0, base["s_v"] + random.uniform(-0.05, 0.05)), 2)
    s_ma = round(max(0.0, base["s_ma"] + random.uniform(-3.0, 3.0)), 1)
    s_mw = round(s_v * s_ma, 1)

    w_v = round(max(0.0, base["w_v"] + random.uniform(-0.10, 0.10)), 2)
    w_ma = round(max(0.0, base["w_ma"] + random.uniform(-1.2, 1.2)), 1)
    w_mw = round(w_v * w_ma, 1)

    b_v = round(base["b_v"] + random.uniform(-0.008, 0.008), 3)
    b_ma = round(base["b_ma"] + random.uniform(-2.0, 2.0), 1)
    b_state = "charging" if b_ma > 5.0 else ("discharging" if b_ma < -5.0 else "idle")

    tot = s_mw + w_mw
    s_share = round((s_mw / tot * 100.0) if tot > 0.1 else 0.0, 1)
    w_share = round(100.0 - s_share, 1) if tot > 0.1 else 0.0
    load_mw = round(max(0.0, 0.85 * s_mw - (b_ma * b_v)), 1)
    autonomy_hrs = round((2.2 * 3.7 * base["soc"] / 100.0) / 0.12, 1)

    return {
        "v": 2,
        "node_id": "node01",
        "fw": "0.3.0-sim",
        "wake": "RAIN" if base["rain"] else "TIMER",
        "boot_count": boot_count,
        "seq": boot_count,
        "uptime_s": uptime_s,
        "active_ms": 1350,
        "next_wake_s": 10,
        "solar": {"v": s_v, "ma": s_ma, "mw": s_mw},
        "wind": {
            "v": w_v,
            "ma": w_ma,
            "mw": w_mw,
            "raw_v": round(max(0.0, base["w_raw"] + random.uniform(-0.1, 0.1)), 3),
        },
        "solar_share_pct": s_share,
        "wind_share_pct": w_share,
        "solar_mwh": round(solar_mwh, 4),
        "wind_mwh": round(wind_mwh, 4),
        "load_mw": load_mw,
        "battery": {
            "v": b_v,
            "ma": b_ma,
            "state": b_state,
            "soc_pct": base["soc"],
            "soc_src": "FUSED",
            "temp_c": round(base["temp_c"] + random.uniform(-0.2, 0.2), 1),
            "autonomy_hrs": autonomy_hrs,
            "sleep_tier": base["tier"],
            "mode": base["mode"],
        },
        "harvesting": {
            "azimuth_deg": base["az"],
            "elevation_deg": base["el"],
            "vawt_rpm": max(0, int(base["rpm"] + random.uniform(-30, 30))) if base["rpm"] > 0 else 0,
        },
        "environment": {
            "lux": round(max(0.0, base["lux"] + random.uniform(-20, 20)), 1),
            "raining": base["rain"],
            "temp_c": round(base["env_t"] + random.uniform(-0.3, 0.3), 1),
            "humidity_pct": round(min(100.0, max(0.0, base["env_rh"] + random.uniform(-1.0, 1.0))), 1),
        },
        "faults": list(base["faults"]),
    }


def main():
    parser = argparse.ArgumentParser(description="SEHIN Zero-Hardware Telemetry Simulator")
    parser.add_argument("--scenario", choices=list(SCENARIOS.keys()), default="midday")
    parser.add_argument("--interval", type=float, default=1.0, help="Seconds between packets")
    parser.add_argument("--count", type=int, default=5, help="Number of packets (0 = infinite)")
    parser.add_argument("--firebase-url", default="", help="Optional Firebase RTDB base URL to PUT live packets")
    args = parser.parse_args()

    solar_mwh = 655.0
    wind_mwh = 0.016
    i = 0
    while args.count == 0 or i < args.count:
        i += 1
        pkt = build_packet(args.scenario, i, solar_mwh, wind_mwh, int(i * args.interval))
        solar_mwh += pkt["solar"]["mw"] * args.interval / 3600.0
        wind_mwh += pkt["wind"]["mw"] * args.interval / 3600.0
        payload = json.dumps(pkt)
        print(f"[{i}] {payload}")
        if args.firebase_url:
            url = f"{args.firebase_url.rstrip('/')}/sehin/node01/live.json"
            req = urllib.request.Request(
                url,
                data=payload.encode("utf-8"),
                method="PUT",
                headers={"Content-Type": "application/json"},
            )
            with urllib.request.urlopen(req, timeout=5) as resp:
                print(f"    -> Firebase HTTP {resp.status}")
        if args.count == 0 or i < args.count:
            time.sleep(args.interval)


if __name__ == "__main__":
    main()
