# SEHIN — Hardware Setup Guide
### For the person with the ESP32 board

Everything in this guide takes about **15 minutes** from scratch.
You need: the ESP32 board connected to the hardware, a PC, and internet access.

---

## What you will end up with

- ESP32 reads solar power, wind power, and battery data every second
- Data is pushed live to Firebase (cloud database)
- Open `index.html` in any browser → live dashboard with charts, no server needed

---

## Step 1 — Install Arduino IDE

1. Go to [arduino.cc/en/software](https://www.arduino.cc/en/software)
2. Download **Arduino IDE 2.x** for Windows → install it
3. Open Arduino IDE

---

## Step 2 — Add the ESP32 board to Arduino IDE

1. In Arduino IDE go to **File → Preferences**
2. In the **"Additional boards manager URLs"** box paste this URL and click OK:
   ```
   https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json
   ```
3. Go to **Tools → Board → Boards Manager**
4. Search `esp32` → find **"esp32 by Espressif Systems"** → click **Install**
   *(this downloads ~300 MB, takes a few minutes)*

---

## Step 3 — Install the ArduinoJson library

1. Go to **Tools → Manage Libraries**
2. Search `ArduinoJson`
3. Find **"ArduinoJson by Benoit Blanchon"** → install version **7.x**

> WiFi and HTTPClient are already included in the ESP32 board package — you do NOT need to install them separately.

---

## Step 4 — Open the firmware file

1. Open the file:
   ```
   firmware/bench/firebase_logger/firebase_logger.ino
   ```
   *(File → Open in Arduino IDE, or double-click the .ino file)*

2. At the top of the file find these two lines and confirm they match your hotspot:
   ```cpp
   #define WIFI_SSID     "AlanWifi"
   #define WIFI_PASSWORD "alanjoy252005"
   ```
   Change them if you are using a different hotspot.

---

## Step 5 — Select the right board and port

1. Plug the ESP32 into your PC via USB
2. In Arduino IDE:
   - **Tools → Board → esp32 → ESP32 Dev Module**
   - **Tools → Port** → select the COM port that appeared when you plugged in
     *(usually COM3, COM4, COM5 — if unsure, unplug and replug to see which one appears)*
3. Leave all other settings as default

---

## Step 6 — Flash the firmware

1. Click the **Upload** button (→ arrow icon, top left)
2. Wait for `Done uploading.` in the bottom bar
3. Open **Tools → Serial Monitor**, set baud rate to **115200**
4. You should see output like:
   ```
   ╔════════════════════════════════╗
   ║   SEHIN  Firebase Logger       ║
   ╚════════════════════════════════╝
   [INA3221] configured
   [ADC] GPIO39 → 11 dB attenuation
   [WiFi] Connecting to AlanWifi......... connected  IP=192.168.x.x

   [SEHIN] Logging every 1 s …
   SOL  5.12V  145.0mA  742.4mW | WIND  4.98V  32.5mA  161.9mW raw=3.021V | BAT  3.960V  -18.4mA discharging  | E sol=0.0002 wind=0.0001 mWh
   [FB] live PUT 200  (312 B)
   [FB] log  PUT 200
   ```
   - **HTTP 200** = data is reaching Firebase ✓
   - If you see `TIMEOUT` on Wi-Fi, check the SSID/password and retry

---

## Step 7 — Set Firebase database rules

*(One-time setup — only needed if the database is newly created)*

1. Go to [console.firebase.google.com](https://console.firebase.google.com)
2. Open project **sehin-e3a41**
3. Click **Realtime Database** in the left menu
4. Click the **Rules** tab
5. Replace the existing rules with:
   ```json
   {
     "rules": {
       ".read": true,
       ".write": true
     }
   }
   ```
6. Click **Publish**

---

## Step 8 — Open the dashboard

1. Open this folder on your PC (from the GitHub repo or the zip your teammate sent):
   ```
   cloud/dashboard/
   ```
2. Double-click **`index.html`** — it opens in your default browser
3. The top-right pill turns **● Live** within 2 seconds
4. You will see:
   - Solar power (mW, V, mA, share %)
   - Wind power (mW, V, mA, raw turbine voltage)
   - Battery voltage, current, and state (charging / discharging / idle)
   - Energy harvested totals (solar mWh, wind mWh)
   - Live power and battery voltage charts (last 60 seconds)

> **No server, no installation needed for the dashboard.**
> It fetches data directly from Firebase in your browser.

---

## Troubleshooting

| Problem | Fix |
|---------|-----|
| Arduino IDE does not show a COM port | Install the USB driver: [CP2102 driver](https://www.silabs.com/developers/usb-to-uart-bridge-vcp-drivers) or [CH340 driver](https://www.wch-ic.com/downloads/CH341SER_EXE.html) depending on your board's USB chip |
| `WiFi TIMEOUT` in Serial Monitor | Hotspot is off, or SSID/password is wrong — check and re-flash |
| `[FB] live PUT 403` | Firebase rules not set — redo Step 7 |
| `[FB] live PUT -1` or connection error | No internet on the hotspot |
| Dashboard pill stays **● Offline** | Firebase rules not set (Step 7), or ESP32 not running |
| All readings show 0.00 | INA3221 not found on I2C — check SDA=GPIO21, SCL=GPIO22 wiring and that the board is powered |
| Serial Monitor shows garbled text | Baud rate is not 115200 — change it in the Serial Monitor dropdown |

---

## Files you need (send these to your friend)

```
firmware/bench/firebase_logger/firebase_logger.ino   ← flash this
cloud/dashboard/index.html                           ← open in browser
cloud/dashboard/app.js                               ← required (same folder)
cloud/dashboard/styles.css                           ← required (same folder)
cloud/dashboard/vendor/chart.umd.min.js              ← required (same folder)
```

All five files must stay in the same folder structure as above.
