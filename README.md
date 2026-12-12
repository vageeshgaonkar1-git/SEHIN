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
  <img src="./assets/block_diagram.png" alt="SEHIN Updated Minimalistic Architecture (Stages 1–3, USB-Powered Bench Build, MQ-135 Omitted)" width="96%"/>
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
  <img src="./assets/hero_node.jpg" alt="SEHIN Hybrid Solar + VAWT IoT Node Hardware Concept" width="84%"/>
</p>

```mermaid
flowchart LR
    SP["2x 5V Solar Panels (Parallel)"] -->|D1 1N5819 + Ch1| OR["Hybrid OR-ing (TP4056 IN+)"]
    VAWT["Stationary VAWT"] -->|D2 + 470uF + 5.1V Zener + MT3608 + Ch2 + D3| OR
    OR --> TP["TP4056 + 18650 (Ch3, B- Guard)"]
    USB["USB 5V >= 1A Rail"] -->|3.3V Bus + VIN Servo| ESP["ESP32-WROOM-32"]
    INA["INA3221 (I2C 0x40) + Node W 1:2 (GPIO 39)"] -.-> ESP
    ENV["BH1750 + DS18B20 (4) + DHT22 (16) + Rain (17)"] -.-> ESP
    TRK["1-Axis Tracker: 2x LDR (32,33) + MG90S (18)"] <-.-> ESP
    ESP -->|I2C 0x3C + Wi-Fi HTTPS| CLOUD["0.96 OLED + Firebase & sehin.vercel.app"]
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
> `firmware/include/pins.h` (PlatformIO) and `firmware/arduino_ide/SEHIN_Arduino_IDE/SEHIN_Arduino_IDE.ino` (Arduino IDE) share the exact **Stages 1–3 USB-powered pin map** (Stage 4 `MQ-135`/`FR120N` intentionally omitted). All analog sensors (`LDR 1/2`, `Wind Raw ADC`) stay strictly on **ADC1 (`GPIO 32–39`)** so Wi-Fi never blocks ADC reads.

| Subsystem | Component / Module | ESP32 Pin / I2C Addr | Current Status |
| :--- | :--- | :--- | :---: |
| **Power Monitor** | `INA3221` 3-Channel High-Side Monitor | `I2C 0x40` (`GPIO 21/22`) | ✅ Stage 1 Built |
| **Solar Path** | `2 × 5 V` Panels (Parallel) + `D1 (1N5819)` | `INA3221 Ch1` | ✅ Stage 1 Built |
| **Wind Path** | `VAWT` + `D2` + `470 µF` + `5.1 V` Zener + `MT3608 (5 V)` + `D3` | `INA3221 Ch2` + `GPIO 39` (`1:2` divider) | ✅ Stage 1 Built |
| **Storage & BMS** | `18650` Li-ion (`B−` protected) + `TP4056` (`DW01A`) | `INA3221 Ch3` | ✅ Stage 1 Built |
| **Local UI & Lux** | `0.96" OLED SSD1306` + `BH1750` Lux Sensor | `I2C 0x3C` & `0x23` (`GPIO 21/22`) | ✅ Stage 2 Integrated |
| **Temp & Rain** | `DS18B20` (`4.7 kΩ` pull-up), `DHT22`, `Rain DO` | `GPIO 4`, `GPIO 16`, `GPIO 17` | ✅ Stage 2 Integrated |
| **1-Axis Tracker** | `2 × LM393 LDR` (`AO`) + `MG90S` Servo (`VIN` + `470 µF`) | `GPIO 32, 33` / `GPIO 18` | ✅ Stage 3 Integrated |
| **Optional Future** | `A3144` Hall RPM / 2nd `MT3608` Battery Rail / 2nd Axis | `GPIO 27` / `GPIO 19, 34, 35` | 🔜 Optional Add-on |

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
| `RAIN` | `GPIO 17 == LOW` | Parks solar panel flat (`90°`), publishes rain alert | `WARN` |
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
4. Flash using **Arduino IDE** (recommended for USB bench demo) or **PlatformIO**:
   - **Arduino IDE (Single-File Stages 1–3):** Open `firmware/arduino_ide/SEHIN_Arduino_IDE/SEHIN_Arduino_IDE.ino`, install the 7 libraries listed in its `README.md`, set `WIFI_SSID`/`WIFI_PASSWORD`, select **ESP32 Dev Module**, and click **Upload**.
   - **PlatformIO (Modular Deep-Sleep Firmware):**
     ```bash
     pio run -d firmware -e esp32dev_demo -t upload   # 10 s demo cycles
     pio run -d firmware -e esp32dev -t upload        # Field 5-tier sleep
     ```

---

## Repository Map

| Path | Purpose |
| :--- | :--- |
| `firmware/arduino_ide/` | Ready-to-upload Arduino IDE sketch (`SEHIN_Arduino_IDE.ino`) for Stages 1–3 on USB power |
| `firmware/src/` | Modular C++17 PlatformIO ESP32 firmware (`main.cpp`, `power/`, `harvesting/`, `sensors/`, `comms/`, `ui/`) |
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

## Next Build Roadmap

1. **Optional Wind RPM (`A3144`):** Wire `A3144 DO` to `GPIO 27` (`VCC → 3V3`, `GND → GND`) and set `#define ENABLE_HALL_RPM 1` in `SEHIN_Arduino_IDE.ino`.
2. **Autonomous Battery Power Rail:** Add a second `MT3608` (`TP4056 OUT+ → MT3608 → 1N5819 → ESP32 VIN`) plus optional `2 × 2.7 V` series supercapacitors (`100 kΩ` balancing resistors) to run completely unplugged from USB.
3. **Optional Dual-Axis Expansion:** Add the second `MG90S` on `GPIO 19` and two more LDRs on `GPIO 34/35`, then flip `#define ENABLE_DUAL_AXIS 1` in `firmware/include/config.h`.

---

## Team & Academic Context

**Course:** Mini Project (`BUE586`) · **Department of Electronics & Computer Engineering**, Sir M. Visvesvaraya Institute of Technology (VTU), Bengaluru (2026–27)  
**Guide:** Dr. Seema S., Associate Professor, Dept. of ECE  
**Team:** Aishwarya G Nadiger (`1MV24UE006`) · Alan Joy V (`1MV24UE008`) · Narendra Babu (`1MV24UE028`) · Vageesh Vishwanath Gaonkar (`1MV24UE047`)
