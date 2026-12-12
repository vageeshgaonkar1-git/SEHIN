# SEHIN — Arduino IDE Edition (`SEHIN_Arduino_IDE.ino`)

Single-file sketch for **Arduino IDE** aligned with **Stages 1–3** of *Full Connections with ESP32 on USB* (Stage 4 `MQ-135` / `FR120N` skipped).

## 1. Install Required Libraries (Arduino IDE → Library Manager)
1. **ArduinoJson** by Benoit Blanchon (`7.x`)
2. **BH1750** by Christopher Laws
3. **OneWire** by Paul Stoffregen
4. **DallasTemperature** by Miles Burton
5. **DHT sensor library** by Adafruit *(install Adafruit Unified Sensor when prompted)*
6. **Adafruit SSD1306** by Adafruit *(install Adafruit GFX Library when prompted)*
7. **ESP32Servo** by Kevin Harrington / John K. Bennett

*(No external INA3221 library is required—INA3221 registers are read directly over `Wire`.)*

## 2. Board & Upload Settings
- **Board:** `ESP32 Dev Module`
- **Serial Monitor:** `115200 baud`
- Open `SEHIN_Arduino_IDE.ino`, update `WIFI_SSID` and `WIFI_PASSWORD` at the top, and click **Upload**.

## 3. Pin Summary
| GPIO | Module |
| :--- | :--- |
| `21 / 22` | I²C `SDA / SCL` — `INA3221 (0x40)`, `BH1750 (0x23)`, `OLED (0x3C)` |
| `39` | Wind turbine raw voltage (`1:2` equal-resistor divider from Node W) |
| `4` | `DS18B20` battery temp (`4.7 kΩ` pull-up to `3V3`) |
| `16` | `DHT22` ambient temp & humidity |
| `17` | Raindrop sensor `DO` (`AO` unconnected) |
| `32 / 33` | LDR Module 1 (Left) & LDR Module 2 (Right) `AO` |
| `18` | `MG90S` servo signal (`red → VIN`, `brown → GND`, `470 µF` cap) |
| `27` | Optional `A3144` Hall RPM (`#define ENABLE_HALL_RPM 1` if wired) |
