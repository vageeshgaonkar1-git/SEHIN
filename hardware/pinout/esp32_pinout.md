# SEHIN — ESP32-WROOM-32 Pinout & Option 1 Power Topology

> **`firmware/include/pins.h` is the single source of truth.
> Aligned with: SEHIN full connections guide (Option 1).**

## ESP32 GPIO Map

| GPIO | Mode | Connected Module | Notes |
|------|------|------------------|-------|
| 21 | I2C SDA | INA3221 (`0x40`), BH1750 (`0x23`), OLED (`0x3C`) | `100 kHz` default; `VCC → 3V3` |
| 22 | I2C SCL | (same bus) | `100 kHz` default |
| 39 | ADC1_3 | Wind turbine node `W` (`1:2` divider) | Input-only; two equal resistors (`≥10 kΩ`) |
| 4  | 1-Wire | DS18B20 DATA | `4.7 kΩ` pull-up to `3V3` (built-in on KY-001) |
| 16 | Digital | DHT22 DATA | `10 kΩ` pull-up to `3V3` if bare 4-pin |
| 17 | Digital IN | Raindrop board `DO` | Leave `AO` unconnected; `VCC → 3V3` |
| 18 | PWM | MG90S Servo (1-axis tilt) | `red → 5V rail` (before D4), `brown → GND`, `470 µF` cap |
| 32 | ADC1_4 | LDR Module 1 `AO` (Front) | `VCC → 3V3`; leave `DO` unconnected |
| 33 | ADC1_5 | LDR Module 2 `AO` (Back) | `VCC → 3V3`; leave `DO` unconnected |
| 27 | ISR IN | A3144 Hall sensor `DO` (optional) | `VCC → 3V3`, `FALLING` ISR |
| 25, 36 | — | Reserved (Stage 4 FR120N & MQ-135 skipped) | Unused |

## Power & Sensing Topology

- **Ground rail:** Single common ground rail tied to `TP4056 IN−` (`OUT−` is the same net; `18650 (−)` goes to `TP4056 B−`, **not** GND).
- **Solar (INA3221 Ch1):** `2 × 5 V` panels in parallel → `D1 (1N5819)` → `+IN1` / `−IN1` → `TP4056 IN+`.
- **Battery (INA3221 Ch3):** `18650 (+)` → `+IN3` / `−IN3` → `TP4056 B+`.
- **Wind (INA3221 Ch2):** `Motor (+)` → `D2 (1N5819)` → `node W` (`470 µF` + `5.1 V` Zener to GND + `GPIO 39` divider) → `+IN2` / `−IN2` → conditioned load path.
- **5 V Rail (`MT3608`):** `TP4056 OUT+/OUT−` → `MT3608` trimmed to `5.00 V` → `5 V rail` (feeds `MG90S` red wire) → `D4 (1N5819)` → `ESP32 VIN`.
