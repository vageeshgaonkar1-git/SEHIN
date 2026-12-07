<div align="center">

# ⚡ SEHIN — Smart Energy Harvesting IoT Node

**Self-Optimizing Solar–Wind Hybrid Energy-Harvesting IoT Node with 5-Tier Intelligent Battery Management & Live Cloud Telemetry**

[![PlatformIO CI](https://img.shields.io/github/actions/workflow/status/vageeshgaonkar1-git/SEHIN/firmware-ci.yml?branch=main&label=Firmware%20CI&logo=platformio)](https://github.com/vageeshgaonkar1-git/SEHIN/actions)
[![Live Dashboard](https://img.shields.io/badge/Live%20Dashboard-sehin.vercel.app-0284c7?logo=vercel)](https://sehin.vercel.app)
[![MCU](https://img.shields.io/badge/MCU-ESP32--WROOM--32-E7352C?logo=espressif)](https://www.espressif.com/)
[![Framework](https://img.shields.io/badge/Framework-PlatformIO%20%7C%20C%2B%2B17-FF7F00?logo=cplusplus)](https://platformio.org/)
[![Cloud](https://img.shields.io/badge/Cloud-Firebase%20RTDB%20%2B%20MQTT%20TLS-FFCA28?logo=firebase)](https://firebase.google.com/)
[![License: MIT](https://img.shields.io/badge/License-MIT-22c55e.svg)](./LICENSE)

[Live Dashboard](https://sehin.vercel.app) · [Architecture](#system-architecture) · [Stage 1 Hardware Proof](#stage-1-hardware-validation-measured) · [Quick Start](#two-path-quick-start) · [Stage 2 Roadmap](#stage-2-build-roadmap)

</div>

---

## Visual Preview

<p align="center">
  <img src="./assets/block_diagram.png" alt="SEHIN Current-Status Functional Architecture separating Stage 1 Built modules from Stage 2 Pending modules" width="96%"/>
</p>

> [!TIP]
> **No hardware required to explore:** Open [**sehin.vercel.app**](https://sehin.vercel.app) and click **Demo Mode** to test live dual-source power flow, threshold-lined voltage trends, rain-park alerts, and Tier 5 load-shedding scenarios right in your browser.

---

## Table of Contents

- [Core Operational Questions Answered](#core-operational-questions-answered)
- [System Architecture](#system-architecture)
- [Hardware & Pin Mapping](#hardware--pin-mapping)
- [System Response & Fault Codes](#system-response--fault-codes)
- [Stage 1 Hardware Validation (Measured)](#stage-1-hardware-validation-measured)
- [Two-Path Quick Start](#two-path-quick-start)
- [Repository Map](#repository-map)
- [Troubleshooting & Current Limitations](#troubleshooting--current-limitations)
- [Stage 2 Build Roadmap](#stage-2-build-roadmap)
- [Team & Academic Context](#team--academic-context)

---

## Core Operational Questions Answered

1. **Is combined solar + wind harvest exceeding node load?** — Tracked live via `INA3221` 3-channel high-side power telemetry (`Ch1` Solar, `Ch2` Wind, `Ch3` Battery) and animated SVG power-flow indicators.
2. **How much battery autonomy remains before blackout?** — Computed from OCV + Coulomb-counted SOC (`SocModel`) and mapped to a 5-tier + Hibernate wake scheduler (`TierPolicy` with `3%` hysteresis).
3. **Which environmental or safety condition triggered an alert?** — Urgency-sorted event log flags `RAIN` (solar panel parks flat), `OVER_TEMP` (`DS18B20 > 45 °C`), `LOW_SOC` (`< 15%`), and `WIND_CUTIN` (`< 2 V`).

---

## System Architecture

<p align="center">
  <img src="./assets/circuit_diagram.png" alt="Stage 1 Solar + Wind Charger Circuit Diagram with INA3221 Monitor" width="84%"/>
</p>

```mermaid
flowchart LR
    SP["2x 5V Solar Panels"] -->|1N5819| INA["INA3221 (0x40)"]
    VAWT["Stationary VAWT"] -->|1N5819 + 470uF + 5.1V Zener| MT["MT3608 Boost (>2V)"] -->|1N5819| INA
    INA --> TP["TP4056 (DW01A)"] --> BAT["18650 Li-ion (3.7V)"]
    BAT --> REG["MP1584 3.3V Buck + FR120N Switch"] --> ESP["ESP32-WROOM-32"]
    INA -.->|I2C 0x40| ESP
    ENV["4x LDR + BH1750 + DS18B20 + A3144 + Rain"] -.-> ESP
    ESP -->|Wi-Fi HTTPS / TLS MQTT| CLOUD["Firebase RTDB & sehin.vercel.app"]
```

<details>
<summary><strong>View Stage 1 Circuit Schematic (Built & Verified)</strong></summary>
<br/>
<p align="center">
  <img src="./assets/circuit_diagram.png" alt="Stage 1 Solar + Wind Charger Circuit Diagram with INA3221 Monitor" width="85%"/>
</p>
</details>

---

## Hardware & Pin Mapping

> [!IMPORTANT]
> `firmware/include/pins.h` is the single source of truth for all GPIOs. All analog sensors (`4x LDR`, `Wind Raw ADC`) are strictly pinned to **ADC1 (`GPIO 32–39`)** because ESP32 **ADC2** is disabled whenever Wi-Fi is active.

| Subsystem | Component / Module | ESP32 Pin / I2C Addr | Current Status |
| :--- | :--- | :--- | :---: |
| **Power Monitor** | `INA3221` 3-Channel High-Side Monitor | `I2C 0x40` (`GPIO 21/22`) | ✅ Stage 1 Built |
| **Solar Path** | `2 × 5 V` Panels (Parallel) + `1N5819` | `INA3221 Ch1` | ✅ Stage 1 Built |
| **Wind Path** | Stationary `VAWT` + `1N5819` + `470 µF` + `5.1 V` Zener + `MT3608` | `INA3221 Ch2` + `GPIO 39` | ✅ Stage 1 Built |
| **Storage & BMS** | `18650` Li-ion + `TP4056` (`DW01A`) | `INA3221 Ch3` | ✅ Stage 1 Built |
| **Solar Tracker** | `4 × LM393 LDR` (`AO`) + `2 × MG90S` Servos | `GPIO 32–35` / `GPIO 18–19` | 🔜 Stage 2 |
| **Load Switch** | `FR120N` / High-Side Switch (`AO3401A`) | `GPIO 25` (`HIGH = ON`) | 🔜 Stage 2 |
| **Wind RPM** | `A3144` Hall-Effect Sensor + Neodymium Magnet | `GPIO 27` (`FALLING` ISR) | 🔜 Stage 2 |
| **Safety & Env** | `DS18B20` (`GPIO 4`), `BH1750` (`0x23`), `Rain` (`GPIO 26`) | 1-Wire / I2C / Digital | 🔜 Stage 2 |

---

## System Response & Fault Codes

| Code / Tier | Trigger Condition | Automated Node Action | Dashboard Severity |
| :--- | :--- | :--- | :--- |
| `T1 FULL` | `SOC >= 80%` | `60 s` wake (`10 s` demo); all sensors, tracker & cloud active | `OK` |
| `T2 NORMAL` | `50% <= SOC < 80%` | `300 s` wake; full sensing & dual-axis solar tracking | `INFO` |
| `T3 ECO` | `30% <= SOC < 50%` | `900 s` wake; widened LDR dead-band, reduced ops | `WARN` |
| `T4 LOW_POWER` | `15% <= SOC < 30%` | `1800 s` wake; servo rail OFF, essential telemetry only | `WARN` |
| `T5 CRITICAL` | `SOC < 15%` | `3600 s` wake; `FR120N` load cutoff, low-SOC heartbeat | `CRITICAL` |
| `T6 HIBERNATE` | `V_batt < 3.30 V` (at rest) | `6 h` deep sleep until battery recovers `>= 3.50 V` | `CRITICAL` |
| `RAIN` | `GPIO 26 == LOW` | Parks solar gimbal flat (`90°/90°`), publishes rain alert | `WARN` |
| `OVER_TEMP` | `DS18B20 > 45.0 °C` | Latches fault & sheds peripheral rail until `< 40.0 °C` | `CRITICAL` |

---

## Stage 1 Hardware Validation (Measured)

> [!NOTE]
> **Scope Transparency:** The results below were measured on physical hardware on **1 Dec 2026** (direct sunlight, `11:57–15:00`). Dual-axis solar tracking, `A3144` Hall RPM, `FR120N` load shedding, and `5-Tier` deep sleep are coded and unit-tested in `firmware/` (`pio test -e native`) and scheduled for **Stage 2** bench integration.

<p align="center">
  <img src="./assets/stage1_charging_curve.png" alt="Stage 1 Measured 18650 Battery Charging Curve from 3.520V to 3.904V" width="70%"/>
</p>

| Measured Metric | Stage 1 Hardware Result | Test Conditions |
| :--- | :--- | :--- |
| **Solar Run Duration** | `~3 hours` (`11:57 – 15:00`) | Direct sun, `2 × 5 V` parallel → `TP4056` → `18650` |
| **Battery Voltage Rise** | `3.520 V → 3.904 V` (`+0.384 V`) | Logged at `1 Hz` via `INA3221` + `ESP32` |
| **Solar Power & Energy** | `190–215 mW` typical (`655 mWh` total) | Peak `310 mW` (`83 mA`); `~88–90%` battery-side transfer |
| **Li-ion Plateau Behavior** | `9–16 min` per `8 mV` step above `3.80 V` | vs. `~1 min` per `8 mV` step below `3.70 V` |
| **VAWT Wind Peak (Fan)** | `23.4 mW` (`4.18 V`, `5.6 mA` on `Ch2`) | Raw node `W` up to `4.51 V`; `MT3608` starts above `~2 V` |

---

## Two-Path Quick Start

### Path A — Run in Browser / Zero Hardware (30 Seconds)

1. Open the hosted dashboard at **[sehin.vercel.app](https://sehin.vercel.app)** (or open `cloud/dashboard/index.html` locally in any browser).
2. Keep **Demo Mode** toggled ON and click through **Midday Sun**, **Cloudy + Wind Gust**, **Rain Alert + Park**, and **Low SOC (Tier 5 Shed)** to verify charts, animated power flow, and alarms.
3. Optional — run the zero-hardware Python telemetry publisher and unit tests locally:
   ```bash
   python3 simulation/mock_telemetry.py --scenario midday --count 5
   pio test -d firmware -e native
   ```

### Path B — Build & Flash Real ESP32 Hardware

> [!WARNING]
> Never commit real Wi-Fi or MQTT credentials. Copy `firmware/include/secrets.example.h` to `firmware/include/secrets.h` (gitignored) before building.

1. Install **VS Code** + **PlatformIO IDE** extension.
2. Clone the repo and create your local secrets file:
   ```bash
   git clone https://github.com/vageeshgaonkar1-git/SEHIN.git
   cd SEHIN
   cp firmware/include/secrets.example.h firmware/include/secrets.h
   ```
3. Run Stage 0 I2C bus verification (`0x40` INA3221, `0x23` BH1750):
   ```bash
   pio run -d firmware -e bench_i2c -t upload
   ```
4. Flash either the **Stage 1 Firebase Logger** (`firmware/bench/firebase_logger/firebase_logger.ino`) or the **Full Modular Firmware**:
   ```bash
   pio run -d firmware -e esp32dev_demo -t upload   # 10 s demo cycles
   pio run -d firmware -e esp32dev -t upload        # Field 5-tier sleep
   ```

---

## Repository Map

| Path | Purpose |
| :--- | :--- |
| `firmware/src/` | Modular C++17 ESP32 firmware (`main.cpp`, `power/`, `harvesting/`, `sensors/`, `comms/`, `ui/`) |
| `firmware/lib/core_logic/` | Hardware-independent SOC model, 5-tier hysteresis policy & RPM math (PC unit-testable) |
| `firmware/bench/` | Standalone bring-up sketches (`firebase_logger.ino`, `i2c_scanner`, `servos_ldr`, `hall_rpm`) |
| `firmware/test/` | Unity native unit tests executed automatically by `.github/workflows/firmware-ci.yml` |
| `cloud/dashboard/` | Zero-build Vercel web dashboard (`index.html`, Chart.js, live SVG flow, Demo Mode, CSV export) |
| `simulation/` | `mock_telemetry.py` zero-hardware JSON telemetry simulator |
| `assets/` | Verified architecture diagram, circuit schematic, Stage 1 charging plot & dashboard preview |
| `docs/` | Bring-up checklist, energy budget worksheet, setup guide & viva demo script |

---

## Troubleshooting & Current Limitations

| Problem | Check / Resolution |
| :--- | :--- |
| `INA3221` not detected on I2C | Verify `SDA = GPIO 21`, `SCL = GPIO 22`, common `GND`, and `3.3 V` supply (never put I2C modules behind a low-side MOSFET). |
| Wind `Ch2` reads `0 mA` in light breeze | `MT3608` requires `>= 2.0 V` at node `W` to start boosting; use a strong fan (`15–20 cm`) or upgrade to a lower-cut-in boost / larger rotor in Stage 2. |
| LDR readings return `0` when Wi-Fi is ON | Ensure all 4 LDRs are wired strictly to **ADC1** (`GPIO 32–35`) and not ADC2. |
| Dashboard shows `NODE OFFLINE` | Confirm mobile hotspot (no college captive portal) and Firebase RTDB rules allow `/sehin/node01/live` reads, or switch to **Demo Mode**. |

---

## Stage 2 Build Roadmap

1. **Power Path & Surge Buffering:** Integrate `15 F, 2.7 V` supercapacitors (in series with balancing resistors) or `2200 µF` low-ESR electrolytic buffer, `MP1584` `3.3 V` buck, and `FR120N` MOSFET load switch on `GPIO 25`.
2. **Solar Tracking & Environmental Sensors:** Wire `4 × LDR` (`AO` on `GPIO 32–35`), `2 × MG90S` servos (`GPIO 18–19`), `BH1750` (`0x23`), `DS18B20` (`GPIO 4`), `Raindrop` (`GPIO 26`), and `A3144` Hall RPM (`GPIO 27`) with hub magnet.
3. **Full Firmware Cutover:** Replace `firebase_logger.ino` with `pio run -d firmware -e esp32dev_demo`, validate deep-sleep current (`Stage 2`), and run a 24-hour soak test (`Stage 4`).

---

## Team & Academic Context

**Course:** Mini Project (`BUE586`) · **Department of Electronics & Computer Engineering**, Sir M. Visvesvaraya Institute of Technology (VTU), Bengaluru (2026–27)  
**Guide:** Dr. Seema S., Associate Professor, Dept. of ECE  
**Team:** Aishwarya G Nadiger (`1MV24UE006`) · Alan Joy V (`1MV24UE008`) · Narendra Babu (`1MV24UE028`) · Vageesh Vishwanath Gaonkar (`1MV24UE047`)
