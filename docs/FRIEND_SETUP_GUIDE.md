# SEHIN — Hardware Setup Guide

**Time needed:** ~15 minutes  
**Dashboard URL:** https://sehin.vercel.app  
**GitHub repo:** https://github.com/vageeshgaonkar1-git/SEHIN

---

## What you will end up with

The ESP32 reads solar, wind and battery data every second and pushes it to Firebase.
The dashboard at **https://sehin.vercel.app** shows live charts — no localhost, no server.

---

## Step 1 — Install VS Code and PlatformIO

> Skip if already installed.

1. Download **VS Code** from [code.visualstudio.com](https://code.visualstudio.com)
2. Open VS Code → go to the **Extensions** panel (Ctrl+Shift+X)
3. Search `PlatformIO IDE` → click **Install**
4. Wait for the install to finish and reload VS Code when prompted

---

## Step 2 — Get the firmware file

You only need **one file:**

```
firmware/bench/firebase_logger/firebase_logger.ino
```

**Option A — From GitHub (recommended)**
1. Go to https://github.com/vageeshgaonkar1-git/SEHIN
2. Navigate to `firmware/bench/firebase_logger/`
3. Click `firebase_logger.ino` → click the **Download raw file** button (↓ icon, top right)

**Option B — Your teammate sends you the file directly**
Just receive the `.ino` file.

---

## Step 3 — Open in VS Code

1. Open VS Code
2. **File → Open Folder** → create a new empty folder called `sehin_firmware` and open it
3. Copy `firebase_logger.ino` into that folder
4. VS Code + PlatformIO will detect it as an Arduino sketch

Alternatively, open it directly:
- **File → Open File** → select `firebase_logger.ino`
- PlatformIO shows the file in the editor

---

## Step 4 — Set your Wi-Fi hotspot

Open `firebase_logger.ino`. Near the top you will see:

```cpp
#define WIFI_SSID     "YOUR_HOTSPOT_SSID"
#define WIFI_PASSWORD "YOUR_HOTSPOT_PASSWORD"
```

Change these to your own hotspot name and password if different. Save the file.

> **Important:** Use a mobile hotspot or a router you control.
> Campus/college Wi-Fi with captive portals will not work.

---

## Step 5 — Install the required library

The firmware needs one library: **ArduinoJson 7.x**

**In PlatformIO (VS Code):**
1. Click the PlatformIO icon (alien head) in the left sidebar
2. Click **Libraries**
3. Search `ArduinoJson`
4. Find **ArduinoJson by Benoit Blanchon** → click **Add to Project** → select your project → confirm

> WiFi and HTTPClient are part of the ESP32 package — no separate install needed.

---

## Step 6 — Select the board and port

1. Connect the ESP32 to your PC via USB
2. In VS Code, click the PlatformIO icon → **Devices** to confirm the board is detected
3. At the bottom of VS Code you will see the board selector — confirm it shows **ESP32 Dev Module**
4. The port (COM3, COM4, etc.) is auto-detected

---

## Step 7 — Flash the firmware

1. Click the **→ Upload** button at the bottom of VS Code (or press `Ctrl+Alt+U`)
2. PlatformIO compiles and uploads — this takes about 30 seconds
3. When done, open the **Serial Monitor** (plug icon at the bottom)
4. Set baud rate to **115200**
5. You should see:

```
╔════════════════════════════════╗
║   SEHIN  Firebase Logger       ║
╚════════════════════════════════╝
[INA3221] configured
[ADC] GPIO39 → 11 dB attenuation
[WiFi] Connecting to Alan......... connected  IP=192.168.x.x

[SEHIN] Logging every 1 s …
SOL  5.12V  145.0mA  742.4mW | WIND  4.98V  32.5mA  161.9mW raw=3.021V | BAT  3.960V  -18.4mA discharging
[FB] live PUT 200  (312 B)
[FB] log  PUT 200
```

**HTTP 200** = data is live in Firebase ✓

---

## Step 8 — Set Firebase database rules (one-time)

> Only needed once. If the database already allows reads/writes, skip this.

1. Go to [console.firebase.google.com](https://console.firebase.google.com)
2. Open project **sehin-e3a41**
3. Click **Realtime Database** → **Rules** tab
4. Replace the existing rules with:

```json
{
  "rules": {
    ".read":  true,
    ".write": true
  }
}
```

5. Click **Publish**

---

## Step 9 — Open the dashboard

Go to: **https://sehin.vercel.app**

The status pill in the top-right turns **● Live** within 2 seconds of the first Firebase push.

You will see:
- **Solar** — voltage, current, power (mW), share %
- **Wind** — voltage, current, power (mW), raw turbine voltage
- **Battery** — voltage, current, state (charging / discharging / idle)
- **Energy harvested** — solar mWh and wind mWh totals (since last boot)
- **Live charts** — 60-second rolling power and battery voltage graphs
- **Raw JSON** — the exact payload from Firebase, updated every second

---

## Troubleshooting

| Symptom | Fix |
|---------|-----|
| PlatformIO does not detect the board | Install the USB driver: [CP2102](https://www.silabs.com/developers/usb-to-uart-bridge-vcp-drivers) or [CH340](https://www.wch-ic.com/downloads/CH341SER_EXE.html) depending on your board's USB chip |
| `[WiFi] TIMEOUT` in Serial Monitor | Check SSID and password, confirm hotspot is on 2.4 GHz (ESP32 does not support 5 GHz) |
| `[FB] live PUT 403` | Firebase rules not set — redo Step 8 |
| `[FB] live PUT -1` | No internet on the hotspot |
| Dashboard pill stays **● Offline** | Firebase rules not set (Step 8), or ESP32 not running |
| All readings show `0.00` | INA3221 not found on I2C — check SDA=GPIO21, SCL=GPIO22 and that the board is powered |
| Serial monitor shows garbled text | Baud rate is not set to 115200 in the Serial Monitor |
| `error: 'StaticJsonDocument' was not declared` | ArduinoJson library not installed or wrong version — redo Step 5 |

---

## Serial output format

Every second the ESP32 prints one line:

```
SOL  V   mA   mW  |  WIND  V   mA   mW  raw=V  |  BAT  V   mA  state  |  E sol=mWh wind=mWh
```

This matches the format from the original hardware test sketch — no changes to the measurement logic.
