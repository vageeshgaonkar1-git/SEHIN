# SEHIN — Final Presentation Results & Engineering Defense Guide

> Use this structure for your **Results & Discussion** slides so every chart, number, and engineering finding you present is **100% backed by measured hardware runs, bench logs, and verified code** without claiming uncollected outdoor field data.

---

## Recommended Slide-by-Slide Flow for the Results Section

### Slide A — Stage 1 Measured Solar & Wind Validation (Real Outdoor + Fan Run)
Use the chart in `assets/stage1_charging_curve.png` and the measured Stage 1 summary table:

| Subsystem | Measured Metric | Value / Observation | Test Setup |
| :--- | :--- | :--- | :--- |
| **Solar Path (`Ch1`)** | 3-Hour Continuous Run (`1 Dec 2026`) | `11:57 → 15:00` (`~3 hours`) | `2 × 5 V` parallel panels → `1N5819 (D1)` → `INA3221 Ch1` → `TP4056` → `18650` |
| **Battery Voltage Rise (`Ch3`)** | Loaded/Terminal Cell Voltage | **`3.520 V → 3.904 V` (`+0.384 V`)** | Logged at `1 Hz` via `INA3221` + `ESP32` |
| **Solar Harvest** | Typical / Peak Power & Total Energy | `190–215 mW` typical, **`310 mW` peak (`83 mA`)**, **`655 mWh` total** | `~88–90%` battery-side transfer efficiency |
| **Li-Ion Charging Dynamics** | Voltage Step Rate | `~1 min` per `8 mV` below `3.70 V` vs `9–16 min` per `8 mV` on the **`3.80 V` plateau** | Explains slower voltage rise between `50%–75%` SOC |
| **Wind Turbine Path (`Ch2`)** | Bench Fan Validation | **`23.4 mW`** (`4.18 V`, `5.6 mA` on `Ch2`), raw `Node W` up to `4.51 V` | `VAWT` → `D2` → `470 µF` → `5.1 V Zener` → `INA3221 Ch2` (`GPIO 39` `1:2` divider) |

**Key takeaway to state aloud:** *"Stage 1 experimentally proved solar-to-18650 energy harvesting (`+0.384 V`, `655 mWh` in 3 hours) and isolated wind power sensing (`23.4 mW`) on the `INA3221` 3-channel telemetry bus."*

---

### Slide B — Stage 2 & 3 Integrated Bench Results (Sensors, Tracker, OLED & Cloud)
Present your verified Stage 2/3 hardware-in-the-loop bench outputs from Serial Monitor, OLED, Firebase, and Telegram:

| Subsystem | Verified Output Observed | Engineering Verification |
| :--- | :--- | :--- |
| **I2C Bus & Power Monitor** | `INA3221 (0x40)`, `BH1750 (0x23)`, `OLED (0x3C)` | All 3 I2C slaves verified; cold-boot `250 ms` rail settle eliminates startup NACKs |
| **Climate & Light Sensing** | `BH1750`: `95–851 lx` indoor; `DHT22 (GPIO 16)`: `23.4–25.0 °C`, `76–79.3 %RH` | `2 s` warm-up + cached last-valid fallback prevents `NaN` spikes |
| **1-Axis Light Tracker** | Front/Back LDR (`GPIO 32/33`) + `MG90S` (`GPIO 18`) | Auto-calibrates LDR gain ratio (`1.01×`), tracks flashlight smoothly within `[−47°, +45°]`, auto-detaches (`INPUT`) in deadband (`±9%`/`±5%`), and parks flat (`0°`) on Rain |
| **Hybrid SOC Estimator** | OCV + Coulomb Fusion (`2200 mAh` curve) | `3.87 V` at `-1 mA` → exact `65.0%` OCV match; `-1 mA` idle vs `-150..-300 mA` active drain verified |
| **Cloud, Web App & Telegram** | Firebase RTDB + 5-Page Dashboard + Bot | Live `PUT /live.json` + `POST /log.json` (`HTTP 200`), remote commands (`PARK`, `TRACK`, `REBOOT`), milestone notifications (`25/50/75/100%`) |

---

### Slide C — Hardware Failure Analysis & Firmware Mitigations (Strong Evaluator Slide!)
Evaluators respect **real troubleshooting and root-cause fixes** far more than idealized claims. Highlight these 4 real hardware findings we discovered and solved:

1. **Indoor LDR Ambient Mismatch & Servo Hunting (`Boot# 1–22`)**
   - *Problem:* Under `~103 lx` indoor light, front/back LDR modules showed a ~6% steady offset (`diff = -0.06`). With the initial `0.03` deadband, the MG90S continuously hunted against the mechanical stop (`servo=90°`), drawing heavy current and wobbling.
   - *Solution:* Widened hysteresis deadband (`0.09` start / `0.05` stop), tightened EMA smoothing, clamped calibration gain (`[0.75, 1.35]`), and auto-detached PWM (`GPIO 18 = INPUT`) once settled.

2. **Boost Converter Surge & Series IR Voltage Sag on Battery-Only Operation**
   - *Problem:* Running `MT3608` (`18650 → 5 V → ESP32 + MG90S`) during Wi-Fi + servo bursts pulls `~0.8–1.2 A` from the cell. Even when resting OCV rebounded to `3.7–3.87 V` (`65%` SOC), voltage sagged across holder/wiring resistance below the ESP32 brownout detector (`ESP_RST_BROWNOUT`), creating a 1–2 second reboot loop.
   - *Solution:*
     - Added **peak-load voltage sag detection (`v_min`, `sag_v`, `VOLT_SAG` fault)** sampled immediately after servo actuation and Wi-Fi TX.
     - Disabled cold-boot servo sweep and blocked servo actuation whenever `V < 3.50 V`, `VOLT_SAG`, `BROWNOUT`, or `Tier ≥ T4`.
     - Added a **brownout loop guard** (`brownout_streak`, `WIFI_POWER_11dBm` / `15dBm` cap) and Dashboard **Offline/Stale (`> 2.5×` wake period)** alerting.

3. **Always-On Bench Drain vs SOC-Tiered Deep Sleep + Wi-Fi Duty Cycling**
   - *Observed:* Continuous bench firmware (`BENCH_CONTINUOUS = 1`) keeps Wi-Fi + CPU + OLED active continuously, draining ~`5%` SOC (`85% → 80%`) in `10–20 min` indoors.
   - *Solution (`esp32dev_demo` / `esp32dev`):* Implemented full **SOC-gated Wi-Fi & peripheral scaling**:
     - **T1 FULL (`≥ 80%`):** Servo ON, OLED ON, Wi-Fi `1/1` wake (`60 s` field / `10 s` demo)
     - **T2 NORMAL (`50–80%`):** Servo ON, OLED ON, Wi-Fi `1/1` wake (`300 s` / `15 s`)
     - **T3 ECO (`30–50%`):** Servo ON, OLED ON, Wi-Fi **`1/2` wakes** + `11 dBm` TX (`900 s` / `20 s`)
     - **T4 LOW_POWER (`15–30%`):** Servo OFF, OLED OFF, Wi-Fi **`1/4` wakes** (`1800 s` / `30 s`)
     - **T5 CRITICAL (`< 15%`):** Servo OFF, OLED OFF, Wi-Fi **`1/6` wakes** (`3600 s` / `45 s`)
     - **T6 HIBERNATE (`< 3.30 V` or repeated brownout):** Servo, OLED & Wi-Fi OFF (`6 h` sleep; urgent alerts bypass Wi-Fi stride when rail permits).

---

### Slide D — Likely Evaluator Questions & Honest Answers

- **Q: "Why don't you have a full 24-hour outdoor Stage 2+3 field graph yet?"**
  - *Answer:* *"We validated our 3-hour outdoor solar charging curve (`3.520 V → 3.904 V`, `655 mWh`) in Stage 1. During Stage 2/3 full integration, combining the MT3608 boost converter, MG90S servo, 5 environmental sensors, and HTTPS Wi-Fi surfaced real current-surge brownout and LDR hysteresis issues on bench testing. We prioritized diagnosing and fixing those in firmware (voltage-sag protection, servo auto-detach, and SOC-tiered Wi-Fi duty cycling) before leaving the prototype unattended outdoors."*
- **Q: "Why did the battery still read `3.87 V` right before/after brownout?"**
  - *Answer:* *"Due to two effects: (1) open-circuit voltage rebound once USB/heavy load stops (`I = -1 mA`), and (2) $I \times R$ voltage sag across cell/holder/boost paths during `~1 A` Wi-Fi and servo spikes. Our updated firmware samples **`V_min` right under servo and Wi-Fi load** so voltage sag is caught before reset."*
- **Q: "How do you prove the SOC & Tier algorithms work without a 24-hour field run?"**
  - *Answer:* *"Three ways: (1) automated native C++ Unity unit tests (`pio test -e native`: `test_soc_model`, `test_tier_policy`, `test_rpm_math`), (2) bench verification matching `3.87 V → 65% SOC` and observing real `85% → 80%` coulomb discharge under load, and (3) live interactive `esp32dev_demo` + Web Dashboard + Telegram bot demonstration."*
