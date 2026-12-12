#pragma once
// ============================================================
//  SEHIN — pins.h
//  SINGLE SOURCE OF TRUTH for all GPIO assignments and I2C
//  addresses.  Human-readable mirror: hardware/pinout/esp32_pinout.md
//  pins.h WINS on any conflict with that document.
//  Aligned with: "Full Connections with ESP32 on USB" (Stages 1-3, Stage 4 MQ-135 skipped)
// ============================================================

// ── I²C bus (all devices, 100 kHz default) ──────────────────
#define PIN_I2C_SDA       21
#define PIN_I2C_SCL       22

// ── I²C device addresses ────────────────────────────────────
#define I2C_ADDR_INA3221  0x40
#define I2C_ADDR_BH1750   0x23
#define I2C_ADDR_BME280   0x76   // SDO → GND (optional)
#define I2C_ADDR_OLED     0x3C

// ── LDR quadrant (ADC1 only — ADC2 unusable with Wi-Fi) ─────
//    Stage 3 uses 2 LDRs on GPIO 32 (Left) & GPIO 33 (Right) powered from 3V3
#define PIN_LDR_NORTH     32    // ADC1_4 — LDR 1 AO (Left / North)
#define PIN_LDR_SOUTH     33    // ADC1_5 — LDR 2 AO (Right / South)
#define PIN_LDR_EAST      34    // ADC1_6 — optional 4-LDR dual-axis (input-only)
#define PIN_LDR_WEST      35    // ADC1_7 — optional 4-LDR dual-axis (input-only)

// ── Servo outputs ────────────────────────────────────────────
//    Stage 3: MG90S red → ESP32 VIN, brown → GND, orange → GPIO 18
#define PIN_SERVO_AZ      18    // azimuth  MG90S, 50 Hz PWM
#define PIN_SERVO_EL      19    // elevation MG90S (optional dual-axis)

// ── Switched power rails (-1 = wired directly to 3V3 / VIN) ─
#define PIN_SERVO_SW      -1    // Stage 4 FR120N skipped; servo powered from VIN
#define PIN_HALL_PWR      -1    // Powered from 3V3 if A3144 is added
#define PIN_RAIN_PWR      -1    // Rain board VCC wired directly to 3V3
#define PIN_SENS_PWR      -1    // LDR modules VCC wired directly to 3V3

// ── Hall RPM sensor (optional A3144) ─────────────────────────
#define PIN_HALL_DO       27    // A3144 digital output, FALLING ISR

// ── Temperature & humidity sensors ───────────────────────────
#define PIN_DS18B20       4     // 1-Wire DQ, 4.7 kΩ pull-up to 3V3
#define PIN_DHT22         16    // DHT22 DATA (10 kΩ pull-up to 3V3 if bare 4-pin)

// ── Raindrop sensor ──────────────────────────────────────────
#define PIN_RAIN_DO       17    // Rain board DO (leave AO unconnected; poll mode)

// ── Wind turbine raw ADC (1:2 resistor divider on GPIO 39) ──
//    Hardware: Node W (5.1 V Zener) → R1 → GPIO 39 → R2 → GND (two equal resistors)
//    Multiply ADC millivolts × WIND_DIVIDER_RATIO (2.0) to recover actual voltage.
#define PIN_WIND_RAW      39    // ADC1_3 — input-only, no pull-up

// ── Reserved / skipped Stage 4 ───────────────────────────────
#define PIN_RESERVED_25   25    // Skipped Stage 4 FR120N SIG
#define PIN_RESERVED_36   36    // Skipped Stage 4 MQ-135 AO
