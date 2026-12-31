# SEHIN — Teammate Setup, Telegram Access & Outdoor Testing Guide

This guide covers:
1. **Complete PC setup (`git clone` / `git init` / `git pull` + VS Code + PlatformIO + Python)**
2. **Giving Telegram Bot (`@The_SEHIN_bot`) access to all teammates**
3. **Verifying real charging % (`SOC %`) reliability**
4. **Multi-day outdoor data collection (Morning / Afternoon / Evening), filtration & charts**
5. **Exact snapshots & final edits needed before submitting the hard-copy report (`TRL 4`)**

---

## 1. Initial Setup on a Teammate's PC

### A. Install Required Software (One-Time)
1. **Git:** Download from [git-scm.com](https://git-scm.com/downloads) and install with default options.
2. **VS Code:** Download from [code.visualstudio.com](https://code.visualstudio.com).
3. **PlatformIO IDE Extension:** Inside VS Code → Extensions (`Ctrl+Shift+X`) → search `PlatformIO IDE` → **Install** → reload VS Code.
4. **Python 3.10+:** Download from [python.org](https://www.python.org/downloads/) (**check "Add Python to PATH"** during install).
5. **USB-to-UART Driver (for flashing ESP32):** Install [CP2102](https://www.silabs.com/developers/usb-to-uart-bridge-vcp-drivers) or [CH340](https://www.wch-ic.com/downloads/CH341SER_EXE.html) matching your ESP32 board's USB chip.

Verify Git and Python in PowerShell / Terminal:
```powershell
git --version
python --version
```

### B. Configure Git Identity (One-Time)
```powershell
git config --global user.name "Your Name"
git config --global user.email "your-github-email@example.com"
```

### C. Get the Repository (First Time)
**Recommended (`git clone`):**
```powershell
cd C:\Users\<YourUsername>
git clone https://github.com/vageeshgaonkar1-git/SEHIN.git
cd SEHIN
```

**Alternative (`git init` inside an existing empty folder):**
```powershell
mkdir SEHIN
cd SEHIN
git init
git remote add origin https://github.com/vageeshgaonkar1-git/SEHIN.git
git branch -M main
git pull origin main
```

### D. Keep Your Local Folder Updated (`git pull`)
Run this inside your `SEHIN` folder before flashing firmware or running scripts:
```powershell
git status
git pull origin main
```

> If `git pull` reports local changes conflict, inspect with `git diff` or save your edits with `git stash`, pull with `git pull origin main`, then restore with `git stash pop`.

### E. Configure Local Secrets (`secrets.h` — never commit passwords!)
```powershell
copy firmware\include\secrets.example.h firmware\include\secrets.h
```
Open `firmware/include/secrets.h` and fill your 2.4 GHz mobile hotspot SSID/password and the Firebase URL (`https://sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app`).

### F. Build & Upload Firmware in PlatformIO
```powershell
# Compile check (all targets)
pio run -d firmware -e esp32dev_bench

# Upload to connected ESP32 (field / demo / bench)
pio run -d firmware -e esp32dev_demo -t upload

# Open Serial Monitor at 115200 baud
pio device monitor -d firmware -b 115200
```

---

## 2. Giving Telegram Bot (`@The_SEHIN_bot`) Access to All Teammates

> **Important rule:** Only **ONE PC** should run `sehin_bot.py` at a time! Telegram rejects two simultaneous `getUpdates` pollers with HTTP `409 Conflict`. All 4 teammates can still message `@The_SEHIN_bot` from their own phones and receive every alert simultaneously.

### Step 1 — Each Teammate Gets Their Chat ID
1. Open Telegram and open **https://t.me/The_SEHIN_bot** (or search `@The_SEHIN_bot`).
2. Tap **Start** and send:
   ```text
   /myid
   ```
3. The bot replies with that teammate's numeric Chat ID (and also prints it on the host PC terminal).

### Step 2 — Host Adds All Teammate Chat IDs to `bot_config.json`
Open `cloud/telegram_bot/bot_config.json` (this file is gitignored so your bot token stays private) and list all teammate IDs under `"chat_ids"`:
```json
{
  "bot_token": "YOUR_EXISTING_BOT_TOKEN",
  "chat_ids": [
    "111111111",
    "222222222",
    "333333333",
    "444444444"
  ],
  "firebase_url": "https://sehin-e3a41-default-rtdb.asia-southeast1.firebasedatabase.app",
  "node_id": "node01",
  "poll_interval_s": 5,
  "stale_timeout_s": 180
}
```
*(Legacy single `"chat_id"` still works, and `"chat_ids"` broadcasts every milestone/rain/fault alert to all listed teammates.)*

### Step 3 — Restart the Bot on the Host PC
```powershell
python cloud\telegram_bot\sehin_bot.py
```
Look for:
```text
[SEHIN BOT] Authenticated with Telegram as @The_SEHIN_bot
[SEHIN BOT] Authorized teammate chat IDs (4): ...
```

### Step 4 — Teammate Commands
- `/start` or `/menu` — interactive button menu
- `/status` or `/snapshot` — live complete snapshot
- `/battery` — voltage, loaded `v_min`, sag, current, SOC %, `mAh`, tier
- `/charging` — 25% → 50% → 75% → 100% milestone tracker & elapsed times
- `/env` — lux, temp, humidity, rain, tilt angle
- `/alerts` — recent Firebase alerts
- `/track` / `/park` / `/soc_on` / `/soc_off` — remote tracker & SOC policy control

---

## 3. Verifying That Charging % (`SOC %`) Is Real & Reliable

Based on auditing `firmware/lib/core_logic/soc_model.cpp`, `firmware/src/power/power_monitor.cpp`, and `firmware/include/config.h`:

| Audit Check | Current Code Behavior | What to Verify on Hardware |
| :--- | :--- | :--- |
| **Cell Capacity** | `config.h` sets `BATT_CAPACITY_MAH = 2200.0f` *(note: `UNIT_TEST` fallback in `soc_model.cpp` defaults to `2500.0f`, hardware builds always use `2200.0f`)* | Confirm your actual 18650 cell label / tested capacity. |
| **Current Direction Sign** | `BATT_CURRENT_SIGN = -1` so `+mA` = charging, `-mA` = discharging | Cover solar panels (USB off): `BAT mA` **must be negative (`-`)**. Put in bright sun (USB off): `BAT mA` **must be positive (`+`)**. |
| **OCV Curve vs Plateau** | Uses 5-point table: `4.20V→100%`, `3.95V→75%`, `3.75V→50%`, `3.60V→25%`, `3.30V→0%` | Notice `3.80–3.85 V` is the flat Li-ion plateau! Compare against the 11-point reference curve reported by `outdoor_logger.py` (`soc_audit_report.txt`). |
| **Resting OCV Calibration** | `fuseOcv()` runs whenever `|I_batt| < 15 mA` (even right after a load burst) | Disconnect solar & ESP32 load for **10 minutes**, measure cell terminals with a digital multimeter (`V_DMM`), compare against `INA3221 Ch3 V` (target error `< 20 mV`). |
| **Full-Charge Anchor** | `anchorFullCharge()` snaps to `100%` when `V ≥ 4.15 V` and charge current `< 50 mA` | Run one full outdoor/bench charge until the TP4056 blue LED turns ON and confirm `SOC` reaches `100%`. |

---

## 4. Multi-Day Outdoor Data Collection, Filtration & Charts

Zero external Python packages are needed (`outdoor_logger.py` and `plot_outdoor_results.py` use only Python 3 standard library).

### A. Collect Data During Outdoor Tests (Morning / Afternoon / Evening)
Deploy the node outdoors (battery + solar + wind + sensors connected, USB unplugged so real battery charging is measured) across **at least 2–3 days**, targeting:
- **Morning:** `06:00 – 11:59`
- **Afternoon:** `12:00 – 15:59`
- **Evening:** `16:00 – 18:59`
- **Night (optional discharge check):** `19:00 – 05:59`

Run **live append-only CSV logging** on one PC/laptop (so nothing is lost if Firebase rotates):
```powershell
python cloud\analysis\outdoor_logger.py --live --interval 30
```
*(Or download all saved records anytime from Firebase `/log.json`:)*
```powershell
python cloud\analysis\outdoor_logger.py --fetch-history
```

Press `Ctrl+C` when a session ends. The script automatically filters bad rows (`batt_v < 1.5 V` or `> 4.45 V`, duplicates, `SOC` out of `0–100%`, missing `DS18B20`), preserves the raw CSV untouched, and writes:
- `cloud/analysis/data/sehin_filtered.csv`
- `cloud/analysis/data/sehin_daily_summary.csv`
- `cloud/analysis/data/sehin_period_summary.csv` *(Morning / Afternoon / Evening / Night breakdown)*
- `cloud/analysis/data/soc_audit_report.txt` *(MAE/bias vs. firmware 5-pt & 11-pt 18650 curves + current sign check)*

### B. Generate Morning / Afternoon / Evening & Multi-Day Charts
```powershell
python cloud\analysis\plot_outdoor_results.py --csv cloud\analysis\data\sehin_filtered.csv
```
For a specific day:
```powershell
python cloud\analysis\plot_outdoor_results.py --csv cloud\analysis\data\sehin_filtered.csv --day 2027-01-02
```
Open `cloud/analysis/data/sehin_outdoor_charts.html` in Chrome/Edge to inspect:
1. Shaded **Morning / Afternoon / Evening** power generation (`Solar mW`, `Wind mW`).
2. **Battery V**, **Reported SOC %**, and **11-pt Resting OCV Ref %** side-by-side.
3. **Lux & Ambient Temp (°C)** weather conditions.
4. **Multi-Day Harvested Energy Bar Chart (`Solar mWh` vs. `Wind mWh`)**.
5. Clean **Period Summary Table** & **SOC Audit Block** ready for `Ctrl+P` PDF or report screenshots!

---

## 5. Checklist of Real Photos & Final Report Updates (Before Hard-Copy Submission)

Keep the report as **TRL 4** (per guide/evaluator feedback: integrated prototype validated in bench & initial field conditions, full multi-day sealed endurance pending) until all outdoor data is finalized.

Capture these **natural photographs & screenshots** to insert in Chapter 7 of the report:
1. **Complete assembled hardware** outdoors under sunlight (solar panels on gimbal, VAWT turbine, ESP32, TP4056 + 18650, INA3221, sensors).
2. **Morning, Afternoon, and Evening panel tilt snapshots** showing the 1-axis tracker angle changing with the sun.
3. **Close-up OLED snapshots** under different conditions (`T1` charging in sun, `T2`/`T3` on battery, rain park `DRY/RAIN`).
4. **Multimeter verification photo** showing `DMM` reading matching `INA3221 Ch3` resting battery voltage.
5. **Web dashboard (`sehin.vercel.app`) screenshots** showing live KPIs & multi-hour curves.
6. **Telegram bot (`@The_SEHIN_bot`) screenshots** showing `/status`, `/charging` milestones, and alert push messages.
7. **Filtered outdoor charts** generated by `plot_outdoor_results.py` (single-day Morning/Afternoon/Evening profile + multi-day bar chart + SOC audit table).

Once you collect the CSVs and photos, share them here and I will update `SEHIN_BUE586_Report_StrictFormat.docx` (setting **TRL 4**, elaborating hardware implementation + multi-condition results + Telegram bot section/photo, and inserting the filtered outdoor graphs & tables) and sync the PPTX!
