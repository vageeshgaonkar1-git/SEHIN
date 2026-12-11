#pragma once
// ============================================================
//  SEHIN — pins.h
//  SINGLE SOURCE OF TRUTH for all GPIO assignments and I2C
//  addresses.  Human-readable mirror: hardware/pinout/esp32_pinout.md
//  pins.h WINS on any conflict with that document.
// ============================================================

// ── I²C bus (all devices, 100 kHz default) ──────────────────
#define PIN_I2C_SDA       21
#define PIN_I2C_SCL       22

// ── I²C device addresses ────────────────────────────────────
#define I2C_ADDR_INA3221  0x40
#define I2C_ADDR_BH1750   0x23
#define I2C_ADDR_BME280   0x76   // SDO → GND
#define I2C_ADDR_OLED     0x3C

// ── LDR quadrant (ADC1 only — ADC2 unusable with Wi-Fi) ─────
#define PIN_LDR_NORTH     32    // ADC1_4
#define PIN_LDR_SOUTH     33    // ADC1_5
#define PIN_LDR_EAST      34    // ADC1_6  input-only, no pull-up
#define PIN_LDR_WEST      39    // ADC1_3  input-only, no pull-up (moved from 35 to free GPIO 35 for wind ADC)

// ── Servo outputs ────────────────────────────────────────────
#define PIN_SERVO_AZ      18    // azimuth  MG90S, 50 Hz PWM
#define PIN_SERVO_EL      19    // elevation MG90S, 50 Hz PWM

// ── High-side servo-rail switch (AO3401A + 2N7002) ──────────
//    HIGH = rail ON; 100 kΩ pull-down keeps rail OFF at boot
#define PIN_SERVO_SW      25

// ── Hall RPM sensor (A3144 on HALL_PWR) ─────────────────────
#define PIN_HALL_DO       27    // A3144 digital output, FALLING ISR
#define PIN_HALL_PWR      17    // 3.3 V supply for A3144 module

// ── Temperature sensor ───────────────────────────────────────
#define PIN_DS18B20       4     // 1-Wire DQ, 4.7 kΩ pull-up

// ── Raindrop sensor ──────────────────────────────────────────
#define PIN_RAIN_DO       26    // module DO (active-LOW when wet)
#define PIN_RAIN_PWR      16    // 3.3 V supply for raindrop module

// ── Switched sensor power (LDR dividers) ────────────────────
#define PIN_SENS_PWR      23    // HIGH only while sampling LDRs

// ── Wind turbine raw ADC (3:1 resistor divider on GPIO 35) ──
//    Hardware: turbine W node → 3:1 voltage divider → GPIO 35
//    Multiply ADC millivolts × WIND_DIVIDER_RATIO (3.0) to recover actual voltage.
//    GPIO 35 is ADC1_7, input-only, no pull-up.
#define PIN_WIND_RAW      35    // ADC1_7 — turbine raw voltage via 3:1 divider

// ── Reserved / unused ────────────────────────────────────────
#define PIN_RESERVED_36   36    // was MQ-135; removed from baseline (H8)
