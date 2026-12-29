#pragma once
// ============================================================
//  SEHIN — config.h
//  All compile-time flags and constants.
//  Every value uses  #ifndef … #define … #endif  so that
//  platformio.ini build_flags override wins.
// ============================================================

// ── Feature flags ────────────────────────────────────────────
#ifndef DEMO_MODE
#define DEMO_MODE            0   // 1 in esp32dev_demo env
#endif

#ifndef ENABLE_FIREBASE
#define ENABLE_FIREBASE      1
#endif

#ifndef ENABLE_MQTT
#define ENABLE_MQTT          0
#endif

#ifndef ENABLE_OLED
#define ENABLE_OLED          1
#endif

#ifndef ENABLE_BME280
#define ENABLE_BME280        0
#endif

#ifndef ENABLE_DHT22
#define ENABLE_DHT22         1   // DHT22 on GPIO 16
#endif

#ifndef ENABLE_MQ135
#define ENABLE_MQ135         0   // removed from baseline (H8)
#endif

#ifndef ENABLE_DUSK_HOME
#define ENABLE_DUSK_HOME     1   // park east at dusk for next sunrise
#endif

#ifndef ENABLE_RAIN_EXT0
#define ENABLE_RAIN_EXT0     0   // 0=poll on timer; 1=bare-plate EXT0 wake
#endif

// ── Magnets & RPM ────────────────────────────────────────────
#ifndef MAGNETS_PER_REV
#define MAGNETS_PER_REV      1   // prefer 2 for ±30 RPM resolution
#endif

#ifndef WIND_DIVIDER_RATIO
#define WIND_DIVIDER_RATIO   2.0f // 1:2 equal-resistor divider on GPIO 39 (PIN_WIND_RAW)
#endif

// ── LDR / tracker ────────────────────────────────────────────
#ifndef WIND_CHARGES_BATTERY
#define WIND_CHARGES_BATTERY 0    // 0 = isolated Ch2 telemetry path; 1 = wind summed into battery charge model
#endif

#ifndef WIND_LOAD_OHMS
#define WIND_LOAD_OHMS       180.0f // Reference load resistance (Ohm) for Ch2 current cross-check
#endif

#ifndef ENABLE_SOLAR_TRACKER
#define ENABLE_SOLAR_TRACKER 0    // 0 = legacy step tracker disabled (using LiveTracker or disconnected); 1 = legacy step tracker
#endif

#ifndef ENABLE_DUAL_AXIS
#define ENABLE_DUAL_AXIS     0    // 0 = 1-axis (2 LDRs on GPIO 32/33 + AZ servo on GPIO 18); 1 = full 4-LDR dual-axis
#endif

#ifndef LDR_ACTIVE_LOW
#define LDR_ACTIVE_LOW       1    // 1 = LM393 modules (lower ADC = brighter, e.g. 340-770 lit vs 2000-2700 dark)
#endif

#ifndef LDR_DEADBAND
#define LDR_DEADBAND         150  // ADC counts; tune on bench
#endif

#ifndef AZ_MIN_DEG
#define AZ_MIN_DEG           15
#endif
#ifndef AZ_MAX_DEG
#define AZ_MAX_DEG           165
#endif
#ifndef EL_MIN_DEG
#define EL_MIN_DEG           20
#endif
#ifndef EL_MAX_DEG
#define EL_MAX_DEG           150
#endif

#ifndef PARK_AZ_DEG
#define PARK_AZ_DEG          90   // rain/storm park pose
#endif
#ifndef PARK_EL_DEG
#define PARK_EL_DEG          90
#endif

#ifndef HOME_AZ_DEG
#define HOME_AZ_DEG          90   // dusk-home east-facing pose
#endif
#ifndef HOME_EL_DEG
#define HOME_EL_DEG          45
#endif

#ifndef TRACK_STEP_DEG
#define TRACK_STEP_DEG       3
#endif

#ifndef MAX_STEPS_PER_WAKE
#define MAX_STEPS_PER_WAKE   5
#endif

#ifndef SERVO_SETTLE_MS
#define SERVO_SETTLE_MS      350  // settle time PER servo (move one at a time)
#endif

// Demo lowers lux gate so a phone torch triggers tracking indoors
#if DEMO_MODE
  #ifndef LUX_MIN_TRACK
  #define LUX_MIN_TRACK      300.0f
  #endif
#else
  #ifndef LUX_MIN_TRACK
  #define LUX_MIN_TRACK      1500.0f
  #endif
#endif

#ifndef LUX_NIGHT
#define LUX_NIGHT            5.0f
#endif

#ifndef NIGHT_CONFIRM_CYCLES
#define NIGHT_CONFIRM_CYCLES 3
#endif

#ifndef WIND_STOW_RPM
#define WIND_STOW_RPM        0    // 0 = disabled; set after bench calibration
#endif

#ifndef RAIN_CLEAR_CYCLES
#define RAIN_CLEAR_CYCLES    3
#endif

#ifndef SENSOR_SETTLE_MS
#define SENSOR_SETTLE_MS     20   // Hall module needs ~20 ms
#endif

// ── Battery & BMS ────────────────────────────────────────────
#ifndef BATT_CURRENT_SIGN
#define BATT_CURRENT_SIGN    -1   // -1 matches Stage 1 INA3221 Ch3 wiring (+ = charging)
#endif

#ifndef BATT_CAPACITY_MAH
#define BATT_CAPACITY_MAH    2200.0f   // Stage 1 tested 18650 cell
#endif

#ifndef BATT_TEMP_MAX_C
#define BATT_TEMP_MAX_C      45.0f
#endif

#ifndef BATT_TEMP_CLEAR_C
#define BATT_TEMP_CLEAR_C    40.0f
#endif

#ifndef BATT_TEMP_MIN_CHARGE_C
#define BATT_TEMP_MIN_CHARGE_C  0.0f
#endif

#ifndef BATT_CUTOFF_V
#define BATT_CUTOFF_V        3.30f
#endif

#ifndef BATT_RESUME_V
#define BATT_RESUME_V        3.50f
#endif

#ifndef BATT_REMOVED_V
#define BATT_REMOVED_V       1.50f    // below this → battery removed / open holder
#endif

#ifndef ENV_TEMP_MAX_C
#define ENV_TEMP_MAX_C       42.0f    // extreme ambient heat alert (DHT22)
#endif

#ifndef ENV_TEMP_MIN_C
#define ENV_TEMP_MIN_C       5.0f     // extreme ambient cold alert (DHT22)
#endif

#ifndef ENV_HUM_MAX_PCT
#define ENV_HUM_MAX_PCT      85.0f    // high humidity condensation risk (DHT22)
#endif

#ifndef ENV_HUM_MIN_PCT
#define ENV_HUM_MIN_PCT      15.0f    // extreme dry alert (DHT22)
#endif

#ifndef NTP_GMT_OFFSET_S
#define NTP_GMT_OFFSET_S     19800L   // UTC+5:30 (IST); adjust for your timezone
#endif

#ifndef NTP_SERVER_1
#define NTP_SERVER_1         "pool.ntp.org"
#endif

#ifndef NTP_SERVER_2
#define NTP_SERVER_2         "time.nist.gov"
#endif

#ifndef SERVO_MIN_BATT_V
#define SERVO_MIN_BATT_V     3.50f    // tune from Stage-1 test
#endif

#ifndef BATT_SAG_V_THRESH
#define BATT_SAG_V_THRESH    3.35f    // loaded voltage sag warning threshold (true low-V danger)
#endif

#ifndef BATT_SAG_DROP_V
#define BATT_SAG_DROP_V      0.55f    // >= 550 mV drop under load warns of weak cell / bad holder
#endif

#ifndef USB_BATT_CURR_THRESH_MA
#define USB_BATT_CURR_THRESH_MA -35.0f // batt current > this (with solar < 350 mW) => USB 5V is supplying ESP32
#endif

// SOC-gated Wi-Fi upload cadence (1 = every wake, N = every Nth wake; alerts bypass)
#ifndef WIFI_STRIDE_T1
#define WIFI_STRIDE_T1       1        // T1 FULL (>=80%)
#endif
#ifndef WIFI_STRIDE_T2
#define WIFI_STRIDE_T2       1        // T2 NORMAL (50-80%)
#endif
#ifndef WIFI_STRIDE_T3
#define WIFI_STRIDE_T3       2        // T3 ECO (30-50%) -> Wi-Fi every 2nd cycle
#endif
#ifndef WIFI_STRIDE_T4
#define WIFI_STRIDE_T4       4        // T4 LOW_POWER (15-30%) -> Wi-Fi every 4th cycle
#endif
#ifndef WIFI_STRIDE_T5
#define WIFI_STRIDE_T5       6        // T5 CRITICAL (<15%) -> Wi-Fi every 6th cycle
#endif

// ── Tier scheduler ───────────────────────────────────────────
#ifndef TIER_HYST_PCT
#define TIER_HYST_PCT        3.0f
#endif

// SOC boundaries (half-open: [lower, upper))
#define TIER1_SOC_MIN        80.0f
#define TIER2_SOC_MIN        50.0f
#define TIER3_SOC_MIN        30.0f
#define TIER4_SOC_MIN        15.0f
// Tier 5: SOC < 15 %

// Field wake intervals (seconds)
#define TIER1_INTERVAL_S     60
#define TIER2_INTERVAL_S     300
#define TIER3_INTERVAL_S     900
#define TIER4_INTERVAL_S     1800
#define TIER5_INTERVAL_S     3600
#define NIGHT_INTERVAL_S     300    // stretched ×5 from base, capped 1800 s
#define HIBERNATE_INTERVAL_S 21600  // 6 h

// Demo wake intervals (seconds)
#define TIER1_DEMO_S         10
#define TIER2_DEMO_S         15
#define TIER3_DEMO_S         20
#define TIER4_DEMO_S         30
#define TIER5_DEMO_S         45

// ── Comms & robustness ───────────────────────────────────────
#ifndef ALERT_COOLDOWN_S
#define ALERT_COOLDOWN_S     600
#endif

#ifndef WIFI_TIMEOUT_MS
#define WIFI_TIMEOUT_MS      8000
#endif

#ifndef ACTIVE_WATCHDOG_S
#define ACTIVE_WATCHDOG_S    20
#endif

#ifndef WIFI_FAIL_BACKOFF
#define WIFI_FAIL_BACKOFF    3   // skip comms for next 2× interval after this many failures
#endif

#ifndef MQTT_BUFFER_BYTES
#define MQTT_BUFFER_BYTES    1024
#endif

#ifndef FIREBASE_HTTP_TIMEOUT_MS
#define FIREBASE_HTTP_TIMEOUT_MS 6000
#endif

// ── SOC model ────────────────────────────────────────────────
#ifndef I_SLEEP_UA
#define I_SLEEP_UA           300.0f   // measure in Stage 2; fill ENERGY_BUDGET.md
#endif

#ifndef SOC_REST_MA_THRESH
#define SOC_REST_MA_THRESH   15.0f    // |I_batt| below this → "at rest"
#endif

#ifndef SOC_FULL_V
#define SOC_FULL_V           4.15f    // full-charge anchor threshold
#endif

#ifndef SOC_FULL_I_MA
#define SOC_FULL_I_MA        50.0f    // taper current below this → anchor
#endif

// ── LDR calibration offsets (ADC counts, subtract from raw) ─
#ifndef LDR_OFFSET_N
#define LDR_OFFSET_N         0
#endif
#ifndef LDR_OFFSET_S
#define LDR_OFFSET_S         0
#endif
#ifndef LDR_OFFSET_E
#define LDR_OFFSET_E         0
#endif
#ifndef LDR_OFFSET_W
#define LDR_OFFSET_W         0
#endif

// Sign conventions: +1 or -1 to handle mirrored gimbal wiring
#ifndef AZ_SIGN
#define AZ_SIGN              1
#endif
#ifndef EL_SIGN
#define EL_SIGN              1
#endif

// ── RTC magic for state validation ───────────────────────────
#define RTC_MAGIC            0xABCD1236UL
