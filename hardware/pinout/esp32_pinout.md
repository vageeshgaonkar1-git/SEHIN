# SEHIN — ESP32-WROOM-32 Pinout

> **`firmware/include/pins.h` is the single source of truth.
> Aligned with: Full Connections with ESP32 on USB (Stages 1–3; Stage 4 MQ-135 skipped).**

| GPIO | Mode | Connected Module | Notes |
|------|------|------------------|-------|
| 21 | I2C SDA | INA3221 (`0x40`), BH1750 (`0x23`), OLED (`0x3C`) | 100 kHz default |
| 22 | I2C SCL | (same bus) | 100 kHz default |
| 39 | ADC1_3 | Wind turbine raw voltage (`1:2` divider) | Input-only; two equal resistors |
| 4  | 1-Wire | DS18B20 DATA | `4.7 kΩ` pull-up to `3V3` |
| 16 | Digital | DHT22 DATA | `10 kΩ` pull-up to `3V3` if bare 4-pin |
| 17 | Digital IN | Raindrop board `DO` | `AO` unconnected; `VCC → 3V3` |
| 18 | PWM | MG90S Servo (Azimuth) | `red → VIN`, `brown → GND`, `470 µF` cap |
| 32 | ADC1_4 | LDR Module 1 `AO` (Left) | `VCC → 3V3` |
| 33 | ADC1_5 | LDR Module 2 `AO` (Right) | `VCC → 3V3` |
| 27 | ISR IN | A3144 Hall sensor `DO` (optional) | `VCC → 3V3`, `FALLING` ISR |
| 25, 36 | — | Reserved (Stage 4 FR120N & MQ-135 skipped) | Unused |
