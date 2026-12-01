# ⚡ SEHIN — Smart Energy Harvesting IoT Node

> **BUE586 · VTU — Sir M. Visvesvaraya Institute of Technology (Sir MVIT)**

**Live Dashboard →** [sehin.vercel.app](https://sehin.vercel.app)  
**Repository →** [github.com/vageeshgaonkar1-git/SEHIN](https://github.com/vageeshgaonkar1-git/SEHIN)

---

## Team

| Member | Role |
|--------|------|
| Narendra Babu M | Power & BMS — INA3221 driver, SOC model, tier policy, thermal guard |
| Alan Joy V | Harvesting & Sensors — dual-axis tracker, Hall RPM, BH1750, raindrop |
| Vageesh Vishwanath Gaonkar | Cloud, MQTT & UI — Wi-Fi/TLS/Firebase, MQTT client, dashboard, OLED |
| Aishwary G Nadiger | Hardware Integration & Testing — wiring, bring-up sketches, Firebase logger, field testing |

---

## What SEHIN is

SEHIN is an off-grid IoT node that harvests energy from two independent sources —
a dual-axis solar panel tracker and a stationary vertical-axis wind turbine (VAWT) —
and manages a single 18650 Li-ion cell with a 5-tier adaptive duty-cycling scheduler.
Every second, it measures power from each source, tracks battery state, and streams
live telemetry to a cloud dashboard via Firebase RTDB.

---

## System Architecture

```
Solar panels (2×5V series)
  └─ CN3791 MPPT charger ──┐
                            ├─ INA3221 (Ch1/Ch2/Ch3) ── ESP32-WROOM-32
Wind VAWT ─ MT3608 boost ──┤        │
  └─ TP4056 charger ────────┘        │ I2C (SDA=21, SCL=22)
                                     │
18650 cell (protected TP4056)        │ GPIO 39 ─ wind ADC (1:2 divider)
  └─ INA3221 Ch3 shunt               │
                                     ▼
                             Firebase RTDB
                             (sehin-e3a41)
                                     │
                                     ▼
                          https://sehin.vercel.app
                          (polls Firebase every 1 s)
```

---

## Hardware

| Component | Purpose | Pin / Address |
|-----------|---------|---------------|
| ESP32-WROOM-32 (30-pin DevKit) | Main MCU | — |
| INA3221 3-ch power monitor | Solar / Wind / Battery V+I | I2C `0x40` SDA=21 SCL=22 |
| CN3791 MPPT charger | Solar charge management | Ch1 input |
| MT3608 boost + TP4056 | Wind charge management | Ch2 input |
| Protected 18650 TP4056 module | Battery interface | Ch3 shunt |
| 4× LDR + 2× MG90S servo | Dual-axis solar tracker | GPIO 32–35 / 18–19 |
| A3144 Hall sensor | VAWT RPM | GPIO 27 (FALLING ISR) |
| BH1750 | Ambient lux | I2C `0x23` |
| DS18B20 | Battery temperature | GPIO 4 (1-Wire) |
| Raindrop sensor module | Rain detection | GPIO 26 |
| SSD1306 OLED (optional) | Local status display | I2C `0x3C` |
| BME280 (optional) | Temp / humidity / pressure | I2C `0x76` |
| AO3401A + 2N7002 | High-side servo-rail switch | GPIO 25 |
| GPIO 39 (ADC1_3) | Wind turbine raw voltage | 1:2 resistor divider |

---

## Firmware

### Single-file logger (what the hardware friend flashes)

```
firmware/bench/firebase_logger/firebase_logger.ino
```

- Reads INA3221 Ch1/Ch2/Ch3 every second
- Reads GPIO 39 ADC (16-sample avg, × 2 for actual turbine voltage)
- Accumulates solar_mWh and wind_mWh totals
- Pushes JSON to Firebase RTDB (`/sehin/node01/live` and `/sehin/node01/log`)
- Reconnects Wi-Fi silently if dropped
- **Only change needed:** `WIFI_SSID` / `WIFI_PASSWORD` at the top

### Full modular firmware (PlatformIO)

```
firmware/src/main.cpp          — cycle sequencer, wake classification, RTC
firmware/src/power/            — INA3221 driver, DS18B20 BMS, sleep manager
firmware/src/harvesting/       — dual-axis tracker, Hall ISR wind monitor
firmware/src/sensors/          — BH1750, raindrop, BME280
firmware/src/comms/            — Wi-Fi fast-reconnect + TLS + MQTT publish
firmware/src/ui/               — SSD1306 OLED
firmware/lib/core_logic/       — SOC model, 5-tier policy, RPM math (unit-testable on PC)
```

Build with PlatformIO:

```bash
# Field build
pio run -d firmware -e esp32dev -t upload

# Demo build (10 s cycles)
pio run -d firmware -e esp32dev_demo -t upload

# Native unit tests (no hardware needed)
pio test -d firmware -e native
```

---

## Dashboard

**URL:** [sehin.vercel.app](https://sehin.vercel.app)

The dashboard is a static HTML page served by Vercel. It polls Firebase RTDB every
second and renders:

| Panel | Shows |
|-------|-------|
| ☀ Solar Power | Voltage · current · power · share % |
| 💨 Wind Power | Voltage · current · power · raw turbine voltage |
| 🔋 Battery | Voltage · current · state (charging / discharging / idle) |
| ⚡ Energy Harvested | Solar mWh · Wind mWh (accumulated since last boot) |
| 📊 Load · Shares | Estimated load mW · source contribution % |
| Live Power chart | 60-second rolling solar + wind power (mW) |
| Battery chart | 60-second rolling battery voltage (V) |
| Raw JSON | Exact Firebase payload, updated every second |

---

## 5-Tier Adaptive Scheduler

The full firmware adjusts wake interval based on battery SOC to protect the cell
and maximise uptime:

| Tier | Mode | SOC range | Field interval | Demo interval |
|------|------|-----------|---------------|---------------|
| 1 | FULL | ≥ 80 % | 60 s | 10 s |
| 2 | NORMAL | 50–80 % | 300 s | 15 s |
| 3 | ECO | 30–50 % | 900 s | 20 s |
| 4 | LOW_POWER | 15–30 % | 1800 s | 30 s |
| 5 | CRITICAL | < 15 % | 3600 s | 45 s |

Tier drops immediately when SOC falls; rises only after `SOC ≥ boundary + 3 %` (hysteresis).

---

## Firebase RTDB Structure

```
sehin-e3a41-default-rtdb
└── sehin/
    └── node01/
        ├── live          ← always-latest snapshot (overwritten every second)
        └── log/
            └── <millis> ← timestamped history entries
```

Each payload:
```json
{
  "uptime_s": 3600,
  "seq": 3600,
  "solar":   { "v": 5.12, "ma": 145.0, "mw": 742.4 },
  "wind":    { "v": 4.98, "ma": 32.5,  "mw": 161.9, "raw_v": 3.021 },
  "battery": { "v": 3.960, "ma": -18.4, "state": "discharging" },
  "solar_share_pct": 82.1,
  "wind_share_pct":  17.9,
  "solar_mwh": 0.2064,
  "wind_mwh":  0.0450,
  "load_mw": 38.2
}
```

---

## Repository Layout

```
SEHIN/
├── vercel.json                      Vercel deployment config
├── firmware/
│   ├── platformio.ini               Exact library versions
│   ├── include/                     config.h  pins.h  types.h  root_ca.h
│   ├── lib/core_logic/              SOC model · tier policy · RPM math
│   ├── src/                         Full modular PlatformIO firmware
│   ├── bench/
│   │   └── firebase_logger/
│   │       └── firebase_logger.ino  ← FLASH THIS (single-file, self-contained)
│   └── test/                        Unity native unit tests
├── cloud/
│   ├── dashboard/
│   │   └── index.html               Self-contained dashboard (CSS+JS inline)
│   ├── firebase/rtdb_rules.json
│   └── schema/                      Telemetry & alert JSON schemas
├── hardware/
│   ├── bom/final_bom.csv
│   └── pinout/esp32_pinout.md
└── docs/
    ├── FRIEND_SETUP_GUIDE.md        ← Hardware person reads this
    ├── SOFTWARE_SPEC.md
    ├── BRINGUP_CHECKLIST.md
    ├── ENERGY_BUDGET.md
    └── VIVA_DEMO_GUIDE.md
```

---

## Quick Start for the Hardware Person

> Full instructions with screenshots: [`docs/FRIEND_SETUP_GUIDE.md`](docs/FRIEND_SETUP_GUIDE.md)

1. Install **VS Code** + **PlatformIO** extension
2. Open `firmware/bench/firebase_logger/firebase_logger.ino`
3. Set `WIFI_SSID` and `WIFI_PASSWORD` at the top of the file
4. Install **ArduinoJson 7.x** via PlatformIO Libraries
5. Connect ESP32 → click **Upload** (→ button in VS Code bottom bar)
6. Set Firebase rules to `".read": true, ".write": true` (one-time)
7. Open **[sehin.vercel.app](https://sehin.vercel.app)** — pill turns **● Live**

---

## Development Milestones

| Tag | Description |
|-----|-------------|
| `v0.1.0-bringup` | I2C scan + bench sketches pass |
| `v0.2.0-harvest-bms` | Tracker + VAWT + INA3221 + tier scheduler |
| `v0.3.0-cloud` | Firebase logger + live Vercel dashboard |
| `v1.0.0-viva` | Soak test passed · demo on battery power |

---

## Security

- TLS: node validates HiveMQ broker via embedded ISRG Root X1 CA (expires 2035-06-04)
- Dashboard uses a subscribe-only MQTT user; Firebase rules scoped to `sehin/node01`
- `secrets.h` and `config.js` are gitignored — never committed

---

## License

MIT © 2025 Narendra Babu M · Alan Joy V · Vageesh Vishwanath Gaonkar · Aishwary G Nadiger
