# SEHIN — ESP32-WROOM-32 Pinout

> **`firmware/include/pins.h` is the single source of truth.
> This document is a human-readable mirror — update pins.h first.**

| GPIO | Mode | Connected Module | Software Constraint |
|------|------|------------------|---------------------|
| 21 | I2C SDA | INA3221, BH1750, BME280, OLED | 100 kHz default |
| 22 | I2C SCL | (same bus) | 100 kHz default |
| 32 | ADC1_4 | LDR North | 8-sample avg; SENS_PWR (GPIO 23) supplies dividers |
| 33 | ADC1_5 | LDR South | as above |
| 34 | ADC1_6 | LDR East | Input-only; no pull-up |
| 39 | ADC1_3 | LDR West (dual-axis) | Input-only; no pull-up (moved from 35) |
| 35 | ADC1_7 | Wind turbine raw voltage (3:1 divider) | Input-only; 16-sample avg × 3.0 |
| 18 | PWM | Servo Azimuth (MG90S) | Switched rail only |
| 19 | PWM | Servo Elevation (MG90S) | Switched rail only |
| 25 | OUT | High-side servo switch (2N7002 gate) | HIGH=ON; 100k pull-down at boot |
| 27 | ISR IN | A3144 Hall sensor DO | FALLING edge, 2ms debounce |
| 17 | OUT | HALL_PWR — 3.3V supply to A3144 | HIGH only during 1s window |
| 4  | 1-Wire | DS18B20 DQ | 4.7kΩ pull-up |
| 26 | IN | Raindrop module DO | Optional EXT0 wake (ENABLE_RAIN_EXT0) |
| 16 | OUT | RAIN_PWR — supply to raindrop module | HIGH only while reading |
| 23 | OUT | SENS_PWR — supply to LDR dividers | HIGH only while sampling |
| 36 | — | Reserved (was MQ-135, removed H8) | Do not use |

## I²C Device Addresses
| Address | Device | Notes |
|---------|--------|-------|
| 0x40 | INA3221 | Power monitor |
| 0x23 | BH1750 | Lux sensor |
| 0x76 | BME280 | Optional; SDO → GND |
| 0x3C | SSD1306 | Optional OLED |

## ADC Notes
- All analog inputs use **ADC1 only** — ADC2 is unusable with Wi-Fi active.
- Use `ADC_11db` attenuation.
- Average ≥ 8 samples per LDR read.
- Strapping pins (0, 2, 5, 12, 15) and flash pins (6–11) are unused.
