# ⚡ SEHIN — Smart Energy Harvesting IoT Node

> **BUE586 · VTU — Sir M. Visvesvaraya Institute of Technology (Sir MVIT)**  
> **Team:** Narendra Babu M · Alan Joy V · Vageesh Vishwanath Gaonkar

Hybrid solar–wind energy harvesting IoT node with adaptive battery management,
dual-axis solar tracking, VAWT RPM monitoring, and 5-tier duty-cycling over MQTT/TLS.

---

## Architecture

```
18650 cell ── protected TP4056 ── INA3221 Ch3 shunt ──┐
                                                        ├── ESP32-WROOM-32
Solar (2×5V series) ── 45°C thermostat ── CN3791 ──────┘
Wind VAWT ── MT3608 ── TP4056 ─────── INA3221 Ch2 ──┘

ESP32 ── MQTT/TLS/8883 ──► HiveMQ Cloud ──► WSS ──► Dashboard (Vercel)
```

---

## Repository Layout

```
SEHIN/
├── firmware/               PlatformIO project  (pio run -d firmware)
│   ├── platformio.ini      exact library versions
│   ├── include/            config.h  pins.h  types.h  root_ca.h
│   ├── lib/core_logic/     soc_model  tier_policy  rpm_math  (unit-testable on PC)
│   ├── src/
│   │   ├── main.cpp        cycle sequencer, wake classification, RTC
│   │   ├── power/          INA3221, DS18B20, sleep manager
│   │   ├── harvesting/     dual-axis tracker, Hall RPM
│   │   ├── sensors/        BH1750, raindrop, BME280
│   │   ├── comms/          Wi-Fi fast-reconnect + TLS + MQTT
│   │   └── ui/             SSD1306 OLED
│   ├── bench/              hardware bring-up sketches
│   └── test/               Unity tests (native env — run on PC)
├── cloud/
│   ├── dashboard/          MQTT.js + Chart.js live dashboard
│   └── schema/             telemetry & alert schemas
├── hardware/
│   ├── bom/final_bom.csv
│   ├── pinout/esp32_pinout.md
│   └── schematics/
└── docs/
    ├── SOFTWARE_SPEC.md
    ├── BRINGUP_CHECKLIST.md
    ├── ENERGY_BUDGET.md
    └── VIVA_DEMO_GUIDE.md
```

---

## Quick Start

### 1. Clone & set up PlatformIO

```bash
git clone https://github.com/vageeshgaonkar1-git/SEHIN.git
cd SEHIN
```

Install [PlatformIO](https://platformio.org/) (VS Code extension or CLI).

### 2. Create `secrets.h`

```bash
cp firmware/include/secrets.example.h firmware/include/secrets.h
# Edit secrets.h with your Wi-Fi SSID/password and HiveMQ credentials
```

### 3. Build & flash

```bash
pio run -d firmware -e esp32dev -t upload       # field build
pio run -d firmware -e esp32dev_demo -t upload  # demo build (10 s cycles)
```

### 4. Run unit tests (no hardware needed)

```bash
pio test -d firmware -e native
```

### 5. Dashboard

```bash
cp cloud/dashboard/config.example.js cloud/dashboard/config.js
# Edit config.js with your HiveMQ WebSocket URL and dashboard_ro credentials
```

Open `cloud/dashboard/index.html` locally, or push to GitHub and deploy on Vercel
(Root Directory: `cloud/dashboard`, no build command needed).

---

## 5-Tier Adaptive Scheduler

| Tier | Mode | SOC | Field interval | Demo |
|------|------|-----|---------------|------|
| 1 | FULL | ≥ 80 % | 60 s | 10 s |
| 2 | NORMAL | 50–80 % | 300 s | 15 s |
| 3 | ECO | 30–50 % | 900 s | 20 s |
| 4 | LOW_POWER | 15–30 % | 1800 s | 30 s |
| 5 | CRITICAL | < 15 % | 3600 s | 45 s |

Tier drops immediately on SOC fall; rises only after `SOC ≥ boundary + 3 %` (hysteresis).

---

## MQTT Topics

| Topic | Direction | QoS | Purpose |
|-------|-----------|-----|---------|
| `sehin/node01/telemetry` | node → cloud | 0 | JSON payload (~600 B) |
| `sehin/node01/alerts` | node → cloud | 1 | RAIN, OVER_TEMP, … |
| `sehin/node01/status` | node → cloud | 1, retain | online / sleeping / offline (LWT) |
| `sehin/node01/cmd` | cloud → node | 1, retain | retained commands with monotonic id |
| `sehin/node01/cmd_ack` | node → cloud | 1 | ack after execution |

---

## Team & Ownership

| Member | Owned modules |
|--------|--------------|
| Narendra Babu M | `src/power/`, SOC model, tier policy, BMS |
| Alan Joy V | `src/harvesting/`, `src/sensors/`, RPM math |
| Vageesh Vishwanath Gaonkar | `src/comms/`, `src/ui/`, `cloud/` |
| (Member 4) | `src/main.cpp`, `include/pins.h`, CI, docs |

---

## Milestones

| Tag | Description |
|-----|-------------|
| `v0.1.0-bringup` | Bench sketches pass (Stage 0–1) |
| `v0.2.0-harvest-bms` | Tracker + VAWT + INA3221 + tier scheduler |
| `v0.3.0-cloud` | MQTT/TLS + dashboard + command protocol |
| `v1.0.0-viva` | Stage 2–4 passed; demo on battery power |

---

## Security

- TLS: node validates HiveMQ broker via `include/root_ca.h` (ISRG Root X1, expires 2035-06-04)
- Dashboard uses a **subscribe-only** `dashboard_ro` user; credentials live in gitignored `config.js`
- Commands require a monotonically-increasing `id`; already-executed ids are silently dropped

---

## License

MIT © 2025 Narendra Babu M, Alan Joy V, Vageesh Vishwanath Gaonkar
