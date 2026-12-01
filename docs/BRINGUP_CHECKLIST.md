# SEHIN — Bring-Up Checklist

Fill in each cell as you test. Pass criteria from §9 of SOFTWARE_SPEC.md.

---

## Stage 0 — Bus & Power Sanity

| Check | Expected | Measured | Pass? | Notes |
|-------|----------|----------|-------|-------|
| I2C scan: INA3221 (0x40) | Responds | | | |
| I2C scan: BH1750 (0x23) | Responds | | | |
| I2C scan: BME280 (0x76) | Responds (optional) | | | |
| I2C scan: SSD1306 (0x3C) | Responds (optional) | | | |
| ADC1 reads with Wi-Fi ON | 0–4095 on all 4 LDR pins | | | |
| Servo rail at boot | 0 V (gate pull-down fitted) | | | |
| SENS_PWR when LOW | 0 V | | | |
| HALL_PWR when LOW | 0 V | | | |
| RAIN_PWR when LOW | 0 V | | | |

**Stage 0 date:** _________  **Signed by (Member 4):** _________

---

## Stage 1 — Isolated Modules

| Module | Test | Expected | Measured | Pass? |
|--------|------|----------|----------|-------|
| LDR N | Torch from north | Highest reading on N pin | | |
| LDR S | Torch from south | Highest reading on S pin | | |
| LDR E | Torch from east | Highest reading on E pin | | |
| LDR W | Torch from west | Highest reading on W pin | | |
| Servos @ 3.8 V | Move AZ+EL | No jitter, no MCU reset | | |
| Servos @ 3.5 V | Move AZ+EL | Note minimum safe voltage | | |
| Hall @ 3.3 V (H3) | Spin VAWT | Count within ±2% of reference | | |
| DS18B20 | Warm gently | ±1°C of reference thermometer | | |
| DS18B20 unplug | Disconnect mid-read | SENSOR_FAULT raised | | |
| INA3221 Ch3 sign | Charge battery | +mA when charging | | |
| Thermostat (H6) | Heat to 45°C in water bath | Opens within ±5°C of rating | | |

**SERVO_MIN_BATT_V decision:** _______ V (from test above)
**Hall test result (H3):** ✓ works at 3.3 V  /  ✗ need reed switch / TMAG5233

**Stage 1 date:** _________  **Signed by (Member 2):** _________

---

## Stage 2 — Sleep & Load Shedding

| Step | Action | I_sleep measured | Target |
|------|--------|-----------------|--------|
| Baseline (stock DevKit) | Deep sleep, all code running | | ≤ several mA expected |
| H4-A: Remove power LED | Desolder LED | | |
| H4-B: External LDO swap | AP2112K-3.3, remove AMS1117 | | ≤ 0.3 mA |
| H4-C (if needed): Remove USB-UART | Only if B fails | | |

**I_SLEEP_UA final value:** _______ µA  → update `config.h`

| Check | Expected | Pass? |
|-------|----------|-------|
| Servo rail in deep sleep | 0 mA | |
| `rtc_boot_count` increments each wake | +1 per wake | |
| Servo angles survive sleep | Same position after wake | |
| Rain pad wet → no reboot loop | Single RAIN alert | |
| Rain alert within one wake interval | ≤ interval_s | |

**Stage 2 date:** _________  **Signed by (Member 1):** _________

---

## Stage 3 — End-to-End Demo

| Check | Expected | Pass? |
|-------|----------|-------|
| Flash `esp32dev_demo` (10 s cycles) | Builds & uploads | |
| Wi-Fi connects (hotspot) | RSSI reported in serial | |
| MQTT TLS connects to HiveMQ Cloud | No error | |
| Telemetry visible on dashboard (≤ 10 s) | JSON received | |
| Torch → tracker moves → new pose in dashboard | | |
| Fan RPM visible in dashboard | RPM > 0 | |
| Wet finger on rain pad → alert ≤ 10 s | RAIN alert in dashboard | |
| `set_demo=0` retained command executes once | Demo off, retained cleared | |

**Network used for test:** hotspot / college Wi-Fi  
**Stage 3 date:** _________  **Signed by (Member 3):** _________

---

## Stage 4 — 24-Hour Soak Test

| Metric | Observed | Acceptable |
|--------|----------|------------|
| Unexpected resets | 0 | 0 |
| SOC vs OCV sanity | Within ±15 points | |
| Tier flapping | None | |
| Full-charge anchor triggered | ≥ 1 time (if charged) | |
| Boot count matches wake count | ≈ wakes | |

**Soak start:** _________  **End:** _________  **Signed by (Member 4):** _________
