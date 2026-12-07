#!/usr/bin/env python3
"""
SEHIN — Zero-Hardware Mock Telemetry Simulator
Generates realistic SEHIN telemetry JSON packets matching cloud/schema/telemetry_schema.json.
Optionally pushes live packets to Firebase RTDB so teammates can test the dashboard
without physical ESP32 hardware.

Usage:
  python3 simulation/mock_telemetry.py --scenario midday --count 10
  python3 simulation/mock_telemetry.py --scenario windy --firebase-url https://<your-db>.firebasedatabase.app
"""

import argparse
import json
import random
import time
import urllib.request

SCENARIOS = {
    "midday": {"s_v": 3.97, "s_ma": 54.0, "w_v": 4.18, "w_ma": 5.6, "w_raw": 4.51, "b_v": 3.904, "b_ma": 48.4, "lux": 24500, "rain": False, "rpm": 840},
    "windy":  {"s_v": 3.42, "s_ma": 14.5, "w_v": 4.82, "w_ma": 27.0, "w_raw": 4.95, "b_v": 3.792, "b_ma": 21.5, "lux": 4200,  "rain": False, "rpm": 1620},
    "rain":   {"s_v": 2.10, "s_ma": 2.0,  "w_v": 4.30, "w_ma": 15.0, "w_raw": 4.60, "b_v": 3.745, "b_ma": -4.2, "lux": 850,   "rain": True,  "rpm": 1180},
    "lowsoc": {"s_v": 0.40, "s_ma": 0.0,  "w_v": 0.28, "w_ma": 0.0,  "w_raw": 0.28, "b_v": 3.440, "b_ma": -8.5, "lux": 12,    "rain": False, "rpm": 0},
}


def build_packet(sc_name: str, boot_count: int, solar_mwh: float) -> dict:
    base = SCENARIOS[sc_name]
    s_v = round(max(0.0, base["s_v"] + random.uniform(-0.05, 0.05)), 2)
    s_ma = round(max(0.0, base["s_ma"] + random.uniform(-3.0, 3.0)), 1)
    s_mw = round(s_v * s_ma, 1)

    w_v = round(max(0.0, base["w_v"] + random.uniform(-0.10, 0.10)), 2)
    w_ma = round(max(0.0, base["w_ma"] + random.uniform(-1.2, 1.2)), 1)
    w_mw = round(w_v * w_ma, 1)

    tot = s_mw + w_mw
    return {
        "node_id": "sehin_node01",
        "boot_count": boot_count,
        "solar": {"v": s_v, "ma": s_ma, "mw": s_mw, "mwh": round(solar_mwh, 2)},
        "wind": {"v": w_v, "ma": w_ma, "mw": w_mw, "raw_v": round(base["w_raw"] + random.uniform(-0.1, 0.1), 2)},
        "solar_share_pct": round((s_mw / tot * 100.0) if tot > 0.1 else 0.0, 1),
        "battery": {"v": round(base["b_v"] + random.uniform(-0.008, 0.008), 3), "ma": round(base["b_ma"] + random.uniform(-2, 2), 1), "temp_c": 29.4},
        "env": {"lux": base["lux"], "raining": base["rain"]},
        "harvesting": {"az": 90 if base["rain"] else 105, "el": 90 if base["rain"] else 62, "rpm": base["rpm"]},
    }


def main():
    parser = argparse.ArgumentParser(description="SEHIN Zero-Hardware Telemetry Simulator")
    parser.add_argument("--scenario", choices=list(SCENARIOS.keys()), default="midday")
    parser.add_argument("--interval", type=float, default=1.0, help="Seconds between packets")
    parser.add_argument("--count", type=int, default=5, help="Number of packets (0 = infinite)")
    parser.add_argument("--firebase-url", default="", help="Optional Firebase RTDB base URL to PUT live packets")
    args = parser.parse_args()

    solar_mwh = 655.0
    i = 0
    while args.count == 0 or i < args.count:
        i += 1
        pkt = build_packet(args.scenario, i, solar_mwh)
        solar_mwh += pkt["solar"]["mw"] * args.interval / 3600.0
        payload = json.dumps(pkt)
        print(f"[{i}] {payload}")
        if args.firebase_url:
            url = f"{args.firebase_url.rstrip('/')}/sehin/node01/live.json"
            req = urllib.request.Request(url, data=payload.encode("utf-8"), method="PUT", headers={"Content-Type": "application/json"})
            with urllib.request.urlopen(req, timeout=5) as resp:
                print(f"    -> Firebase HTTP {resp.status}")
        if args.count == 0 or i < args.count:
            time.sleep(args.interval)


if __name__ == "__main__":
    main()
