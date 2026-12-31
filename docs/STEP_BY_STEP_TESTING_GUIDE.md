# SEHIN — Step-by-Step Testing & Verification Flow Guide

Follow this document **in order from Step 0 to Step 7** every time you bring up, verify, or run outdoor tests on the SEHIN node. Each step specifies **what to do**, **what output/behavior you MUST observe**, and **what to fix if it does not match**.

> **Note on Firmware Environments** (`firmware/platformio.ini`)
> - `esp32dev_bench` — Always-awake continuous mode (`BENCH_CONTINUOUS=1`), best for initial hardware, sensor, and tracker bench testing.
> - `esp32dev_demo` — Short wake intervals (`10–45 s`, lower lux gate `300 lux`), best for indoor demos and Telegram/dashboard remote command testing.
> - `esp32dev` — Field deployment mode (`60 s–3600 s` deep-sleep tiers, `1500 lux` gate), best for **multi-day outdoor battery testing**.

---

## Step 0 — Pre-Power Safety & Physical Check (Do Before Plugging In)

1. **Inspect wiring with power OFF:**
   - All modules share a common `GND`.
   - `18650` cell polarity (`+` / `-`) is correct in the holder and connected through `TP4056 + DW01A`.
   - I2C lines (`SDA`, `SCL`) are secure to `INA3221 (0x40)`, `BH1750 (0x23)`, and `OLED (0x3C)`.
   - `MG90S` servo signal is on `GPIO 18`; LDR front/back `AO` pins are on `GPIO 32` / `GPIO 33`.
   - `DHT22` data is on `GPIO 16`; rain sensor `DO` is on `GPIO 17`.
2. **Baseline battery check (multimeter):**
   - Measure resting `18650` voltage across the cell terminals **before** powering the ESP32.
   - Expected: **3.70 V – 4.20 V** for testing (`≥ 3.95 V` recommended for battery-only servo testing).
   - If `< 3.55 V`, charge the cell via `TP4056` first so the ESP32 does not enter brownout/reboot loops.
3. **Prepare network & local secrets:**
   - Ensure a **2.4 GHz** Wi-Fi / mobile hotspot is ON (ESP32 does not connect to 5 GHz).
   - Confirm `firmware/include/secrets.h` matches the hotspot SSID/password and Firebase URL (do **not** commit `secrets.h`).

**Pass gate:** Zero loose/shorted wires, battery `≥ 3.70 V`, hotspot ready.

---

## Step 1 — Firmware Build & Flash Flow

Run from the repository root (`SEHIN/`):

```powershell
# 1. Verify build compiles cleanly (no warnings/errors blocking link)
pio run -d firmware -e esp32dev_bench

# 2. Flash to the connected ESP32
pio run -d firmware -e esp32dev_bench -t upload

# 3. Open Serial Monitor at 115200 baud
pio device monitor -d firmware -b 115200
```

*(When switching to field outdoor testing later, replace `esp32dev_bench` with `esp32dev`.)*

**Expected flow:**
1. PlatformIO compiles and prints `[SUCCESS]`.
2. Upload completes with `Hard resetting via RTS pin...`.
3. Serial Monitor prints the boot banner and `[SEHIN] ======== WAKE ========`.

**If upload fails:** Hold the ESP32 `BOOT` button when `Connecting...` appears; verify the CP2102/CH340 COM port driver is installed.

---

## Step 2 — Cold Boot & Sensor Check Flow

Keep any torch/flashlight **OFF** for the first 2 seconds after pressing `EN` (reset) so the LDR tracker calibrates against ambient light.

### Expected Serial Output Flow (in order)
1. `[SEHIN] Wake: COLD_BOOT  Boot#: 1`
2. `[INA3221] Ready`
3. `[ENV] BH1750 ready`
4. `[ENV] DHT22 ready on GPIO 16`
5. `[TRK] geometry: fwdSign=+1 behind=90 horizontal=137 forward limit=175`
6. `[TRK] calibrating - keep any torch OFF...` → `[TRK] calibrated: front=... back=... -> front gain=...`
7. `SENSOR CHECK` table:

| Sensor / Bus | Expected Result | Pass Criteria | If FAIL / Wrong |
| :--- | :--- | :--- | :--- |
| `INA3221 (0x40)` | `OK` | Solar V/mA/mW & Batt V/mA look plausible | Check I2C `SDA/SCL`, 3.3 V, common GND |
| `Wind raw (GPIO39)` | Voltage shown | `~0.0–0.4 V` when still; rises when turbine spins | Check divider wiring & GND |
| `BH1750 (0x23)` | `OK` | `> 0 lux` in lit room; rises under torch | Check `0x23` address & I2C lines |
| `DHT22 (GPIO16)` | `OK` | Reasonable `°C` and `%RH` (not `0.0 %RH`) | Re-seat data wire, check 3.3 V & wait 1–2 cycles |
| `DS18B20 (GPIO4)` | `OK` *(if fitted)* | Valid °C (`-10..60 °C`), not `-127.0` | Check 4.7 kΩ pull-up / DATA / VCC / GND *(optional non-blocking fault if disconnected)* |
| `Rain (GPIO17)` | `dry` when dry | Switches to `RAINING` when wet drop bridges pad | Adjust blue potentiometer screw on LM393 rain board |
| `LDR (32 / 33)` | `OK` | Both pins read `0–4095`, not stuck at `0` or `4095` | Check AO pins (not DO!) and module power |
| `OLED (0x3C)` | `OK` | Clear status screen, no garbled pixels | Check `0x3C` I2C wiring |

### Expected OLED Flow
- Top banner shows current tier (`SEHIN T1`, `T2`, etc.) and `SOC %` (or charging status).
- Rows display `BAT` (V, mA, temp), `SOL` (V, mA, mW), `WND` (V, mA), `ENV` (°C, %RH, lux), and tilt / rain / boot counter.

**Pass gate:** `INA3221`, `BH1750`, `DHT22`, `LDR (32/33)`, and `OLED` all show `OK`.

---

## Step 3 — Solar Tracker Calibration & Tilt Response Flow

Current calibrated parameters in `firmware/src/harvesting/live_tracker.h`:
- `TRK_DEADBAND = 0.03f` (holds steady when `|diff| < 0.03`)
- `TRK_GAIN = 8.0f`
- `TRK_MAX_STEP = 3.0f`
- `TRK_MIN_TOTAL = 300` (holds still when too dark)
- `TRK_UPDATE_MS = 50`

### Exact Test Sequence
1. **Ambient hold test (no torch):** After calibration finishes, panel sits near horizontal (`tilt ≈ 0°`, `servo ≈ 137°`) and **does not jitter or hunt** continuously.
2. **Front LDR test:** Shine a phone torch ~15–20 cm from the **front** LDR (`GPIO 32`).
   - **Expected:** `diff` becomes positive (`> +0.03`), servo smoothly tilts **forward** toward the light, and stops smoothly once balanced or at the forward limit.
3. **Back LDR test:** Move the torch to the **back** LDR (`GPIO 33`).
   - **Expected:** `diff` becomes negative (`< -0.03`), servo smoothly tilts **backward** toward the light.
4. **Equal/removed light test:** Turn torch OFF.
   - **Expected:** Servo holds position quietly with minimal wobble (or detaches after settling).
5. **Rain-park test:** Place a drop of water on the rain sensor pad.
   - **Expected:** Serial prints `[TRK] Rain detected — parked horizontal (0 deg tilt)`, OLED shows rain/park status, panel moves flat to `0°` and stays parked. Wipe dry → after `RAIN_CLEAR_CYCLES` (`3` dry reads), serial prints `[TRK] Rain cleared — tracking resumed`.

### Serial Bench Commands (while Serial Monitor is open)
- `c` — recalibrate LDR baseline (keep torch **OFF**)
- `h` — move panel horizontal & pause tracking
- `p` — toggle tracking pause/resume
- `d` — flip front/back LDR direction if it moves away from the torch
- `b` — invert bright/dark polarity if needed (keep torch **OFF**)
- `f` — flip servo forward direction
- `+` / `-` — nudge servo ±5° manually (pauses tracking)

**Pass gate:** Panel tilts toward whichever LDR receives light, holds still without jitter at rest, and parks flat when rain pad is wet.

---

## Step 4 — Battery, Current Sign & SOC % Verification Flow

This step proves the reported charging `%` (`SOC %`) is trustworthy before collecting final outdoor results.

1. **Current Direction Sign Check (`BATT_CURRENT_SIGN = -1`):**
   - Unplug USB so the system runs from **battery + solar only**.
   - **Test A (shaded/covered solar panel):** Look at `BAT mA` on Serial/OLED.
     - **Expected:** **Negative (`-mA`)** (battery is discharging to power the node).
   - **Test B (bright direct sunlight):** Expose solar panels to sun.
     - **Expected:** **Positive (`+mA`)** (battery is charging) or noticeably less negative than shaded.
   - *If Test A reads `+mA` or strong charging reads `-mA`, flip `BATT_CURRENT_SIGN` in `firmware/include/config.h`.*

2. **Resting Voltage Accuracy Check (DMM vs INA3221):**
   - Disconnect solar and ESP32 load from the cell for **10 minutes** so voltage settles.
   - Measure cell terminals with a digital multimeter (`V_DMM`).
   - Reconnect briefly and compare `INA3221 Ch3 V` against `V_DMM`.
   - **Pass target:** `|V_DMM - V_INA3221| < 0.020 V` (`20 mV`).

3. **SOC Tier & Wi-Fi Stride Behavior:**
   - Verify reported tier matches `config.h`:
     - `T1 FULL` (`≥ 80%`) — Wi-Fi every wake, full servo tracking
     - `T2 NORMAL` (`50–80%`) — Wi-Fi every wake
     - `T3 ECO` (`30–50%`) — Wi-Fi every 2nd wake
     - `T4 LOW_POWER` (`15–30%`) — Wi-Fi every 4th wake
     - `T5 CRITICAL` (`< 15%`) — Wi-Fi every 6th wake
   - Hysteresis is `3%` (`TIER_HYST_PCT`) to prevent rapid tier flapping.

4. **Full-Charge Anchor Check (do once outdoors or on TP4056 bench charge):**
   - Charge until the `TP4056` **blue LED** turns ON (end of CV taper, `V ≥ 4.15 V` and charge current `< 50 mA`).
   - **Expected:** Firmware `anchorFullCharge()` snaps `SOC` to `100%` and Telegram bot fires the `100%` milestone alert.

5. **Voltage Sag / Brownout Check (battery-only):**
   - Run on battery alone (no USB) and watch OLED/Serial during Wi-Fi connect + servo move.
   - **Expected:** Zero reboot loops (`rst:0x1` should NOT repeat). If the cell sags below `3.35 V` (`BATT_SAG_V_THRESH`) or drops `≥ 0.55 V` (`BATT_SAG_DROP_V`), recharge or check battery holder spring/wire resistance.

**Pass gate:** `BATT_CURRENT_SIGN` verified, `|V_DMM - V_INA3221| < 20 mV`, no reboot loops on battery-only at `≥ 3.95 V`.

---

## Step 5 — Wi-Fi, Firebase, Dashboard & Telegram Bot Flow

### A. Wi-Fi & Firebase Telemetry
**Expected Serial output:**
```text
[WIFI] Connected in ... ms  RSSI=...
[NTP] Synced epoch=...
[FB] PUT /live.json -> 200
[FB] POST /log.json -> 200
```
- **Pass criteria:** HTTP `200` on both `PUT /live.json` and `POST /log.json`, and valid real Unix epoch from NTP.
- **If failed:** Verify hotspot is 2.4 GHz, has internet access, and `secrets.h` URL matches `https://sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app`.

### B. Web Dashboard (`https://sehin.vercel.app`)
1. Open the dashboard and confirm live values update within 1 wake cycle and match Serial/OLED.
2. Check multi-page views (Overview, Solar/Power, Battery/SOC, Environment, Controls/Alerts).
3. Test **SOC Policy Switch** (`/soc_on` vs `/soc_off`) and confirm mode updates on the next wake.
4. Test **Park / Track** buttons — confirm the servo reacts on the next wake cycle and clears the queued command afterward.

### C. Telegram Bot (`@The_SEHIN_bot`)
> Run `sehin_bot.py` on **ONE PC only** (two pollers cause Telegram HTTP `409 Conflict`).

1. Start the bot on the host PC:
   ```powershell
   python cloud\telegram_bot\sehin_bot.py
   ```
   **Expected terminal output:**
   ```text
   [SEHIN BOT] Authenticated with Telegram as @The_SEHIN_bot
   [SEHIN BOT] Authorized teammate chat IDs (...): ...
   ```
2. Teammate access check: each teammate sends `/myid` → host adds IDs to `"chat_ids"` in gitignored `cloud/telegram_bot/bot_config.json` → restart bot.
3. Test commands in sequence on Telegram and confirm each replies cleanly:
   - `/start` or `/menu` → inline button menu appears
   - `/status` or `/snapshot` → complete live snapshot matches dashboard
   - `/battery` → V, `v_min`, sag, mA, SOC %, tier
   - `/charging` → `25% → 50% → 75% → 100%` milestone table
   - `/env` → lux, °C, %RH, rain, tilt angle
   - `/alerts` → recent Firebase alerts
   - `/park` → panel parks flat on next wake → `/track` → tracking resumes
   - `/soc_on` / `/soc_off` → toggles `force_soc_policy` in Firebase

**Pass gate:** Firebase `200`, dashboard matches node, and Telegram bot responds to all authorized teammates.

---

## Step 6 — Multi-Day Outdoor Testing, Filtration & Graphing Flow

1. **Flash field firmware** before placing outdoors:
   ```powershell
   pio run -d firmware -e esp32dev -t upload
   ```
2. **Deploy outdoors on BATTERY ONLY (USB unplugged):**
   - Place solar gimbal with clear south/open sky view, unobstructed from morning to evening.
   - Start live logging on **one PC** (optional if always-on; otherwise fetch from Firebase later):
     ```powershell
     python cloud\analysis\outdoor_logger.py --live --interval 30 --out cloud\analysis\data\sehin_raw_session.csv
     ```
   - Or download accumulated Firebase `/log.json` records at the end of each day:
     ```powershell
     python cloud\analysis\outdoor_logger.py --fetch-history --out cloud\analysis\data\sehin_raw_multiday.csv
     ```
   - Target **2–3 days** covering:
     - **Morning:** `06:00 – 11:59`
     - **Afternoon:** `12:00 – 15:59`
     - **Evening:** `16:00 – 18:59`
     - **Night (optional discharge curve):** `19:00 – 05:59`
3. **Verify automatic filtration & SOC audit output:**
   When stopped (`Ctrl+C`) or after `--fetch-history` / `--analyze`, check `cloud\analysis\data\`:
   - `sehin_filtered.csv` — clean data (duplicates, invalid `batt_v < 1.5 V` / `> 4.45 V`, bad SOC/humidity/temp dropped)
   - `sehin_daily_summary.csv` — multi-day `Solar mWh` / `Wind mWh`
   - `sehin_period_summary.csv` — `Morning` / `Afternoon` / `Evening` / `Night` breakdown
   - `soc_audit_report.txt` — MAE & bias vs. firmware 5-pt curve and standard 11-pt 18650 resting OCV curve + `Current Sign Check`
4. **Generate printable charts (Morning / Afternoon / Evening + multi-day bars):**
   ```powershell
   # Latest available day + multi-day bar chart
   python cloud\analysis\plot_outdoor_results.py --csv cloud\analysis\data\sehin_filtered.csv --out cloud\analysis\data\sehin_outdoor_charts.html

   # Specific day (e.g., 2027-01-02)
   python cloud\analysis\plot_outdoor_results.py --csv cloud\analysis\data\sehin_filtered.csv --day 2027-01-02 --out cloud\analysis\data\sehin_outdoor_charts_day1.html
   ```
   Open the generated HTML file in Chrome/Edge → verify shaded Morning/Afternoon/Evening bands, power curves, battery V vs. SOC %, weather curves, and multi-day bar chart → print (`Ctrl+P`) or screenshot for the final report.

---

## Step 7 — Photos, Screenshots & Final TRL 4 Report Inputs

Before updating the final hard-copy Word report and PPT (keep **TRL 4**), collect:
1. Full assembled hardware outdoors (solar tracker, wind turbine, electronics box, battery).
2. 3 tilt photos from one day (**Morning**, **Afternoon**, **Evening**) showing sun tracking angle change.
3. OLED close-ups (`T1` charging, `T2`/`T3` discharging, rain park).
4. Multimeter (`DMM`) photo verifying resting battery voltage vs. `INA3221 Ch3`.
5. Web dashboard screenshots (`sehin.vercel.app`) showing live telemetry & multi-hour curves.
6. Telegram bot (`@The_SEHIN_bot`) screenshots (`/status`, `/charging`, and an alert notification).
7. Generated `sehin_outdoor_charts.html` screenshots + `sehin_daily_summary.csv`, `sehin_period_summary.csv`, and `soc_audit_report.txt`.

---

## Printable Quick Sign-Off Flow Sheet

| Step | Test | Key Pass Criteria | Measured / Notes | Pass? |
| :--- | :--- | :--- | :--- | :---: |
| 0 | Safety & resting `V_batt` | No shorts, common GND, `V ≥ 3.70 V` | `_____ V` | `[ ]` |
| 1 | Build & upload firmware | `[SUCCESS]`, clean Serial boot banner | | `[ ]` |
| 2 | Cold-boot `SENSOR CHECK` | `INA3221`, `BH1750`, `DHT22`, `LDR`, `OLED` = `OK` | | `[ ]` |
| 3 | Solar tracker + rain park | Follows torch smoothly, no jitter, parks flat when wet | | `[ ]` |
| 4 | Current sign & DMM check | Shade `-mA`, sun `+mA`, `\|DMM−INA\| < 20 mV` | `____ mV` | `[ ]` |
| 4b | Battery-only & full anchor | Zero reboot loops; `TP4056` blue LED → `100%` | | `[ ]` |
| 5 | Firebase + Dashboard | HTTP `200`, live matches Serial, controls work | | `[ ]` |
| 5b | Telegram bot multi-user | `/myid`, `/status`, `/charging`, `/park`, `/track` OK | | `[ ]` |
| 6 | Multi-day outdoor logs | Clean `sehin_filtered.csv`, `soc_audit_report.txt`, HTML charts | Days: `___` | `[ ]` |
| 7 | Photos & screenshots | All 7 items captured for TRL 4 report & PPT | | `[ ]` |

**Tested by:** ___________________ &nbsp;&nbsp; **Date:** ______________
