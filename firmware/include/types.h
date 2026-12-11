#pragma once
// ============================================================
//  SEHIN — types.h
//  Shared data structures used across all firmware modules.
// ============================================================

#include <stdint.h>
#include <stdbool.h>

// ── Sleep tiers ─────────────────────────────────────────────
enum class SleepTier : uint8_t {
    FULL       = 1,  // SOC ≥ 80 %
    NORMAL     = 2,  // 50–80 %
    ECO        = 3,  // 30–50 %
    LOW_POWER  = 4,  // 15–30 %
    CRITICAL   = 5,  // < 15 %
    HIBERNATE  = 6,  // V_batt < BATT_CUTOFF_V
};

// ── Power / operational mode string ─────────────────────────
inline const char* tierModeName(SleepTier t) {
    switch (t) {
        case SleepTier::FULL:      return "FULL";
        case SleepTier::NORMAL:    return "NORMAL";
        case SleepTier::ECO:       return "ECO";
        case SleepTier::LOW_POWER: return "LOW_POWER";
        case SleepTier::CRITICAL:  return "CRITICAL";
        case SleepTier::HIBERNATE: return "HIBERNATE";
        default:                   return "UNKNOWN";
    }
}

// ── SOC source ───────────────────────────────────────────────
enum class SocSrc : uint8_t {
    OCV     = 0,
    COULOMB = 1,
    FUSED   = 2,
};

inline const char* socSrcName(SocSrc s) {
    switch (s) {
        case SocSrc::OCV:     return "OCV";
        case SocSrc::COULOMB: return "COULOMB";
        case SocSrc::FUSED:   return "FUSED";
        default:              return "OCV";
    }
}

// ── Fault flags (bit-field, several can coexist) ─────────────
struct FaultFlags {
    bool over_temp    : 1;
    bool sensor_fault : 1;
    bool brownout     : 1;
    bool cold_charge  : 1;
    bool wifi_degraded: 1;
    bool low_soc      : 1;
    uint8_t _reserved : 2;

    void clear() {
        over_temp = sensor_fault = brownout =
        cold_charge = wifi_degraded = low_soc = false;
    }
    bool any() const {
        return over_temp || sensor_fault || brownout ||
               cold_charge || wifi_degraded || low_soc;
    }
};

// ── INA3221 channel snapshot ─────────────────────────────────
struct PowerChannel {
    float voltage_v  = 0.0f;
    float current_ma = 0.0f;
    float power_mw   = 0.0f;
};

// ── Full power snapshot (all three INA3221 channels) ─────────
struct PowerSnapshot {
    PowerChannel solar;   // Ch1: solar input
    PowerChannel wind;    // Ch2: wind boost output
    PowerChannel batt;    // Ch3: battery (+ = charging)
    float wind_raw_v      = 0.0f;  // GPIO 35 raw turbine voltage (3:1 divider)
    float solar_share_pct = 0.0f;
    float wind_share_pct  = 0.0f;
    float solar_mwh       = 0.0f;
    float wind_mwh        = 0.0f;
    float load_mw         = 0.0f;
};

// ── Harvesting snapshot ──────────────────────────────────────
struct HarvestSnapshot {
    float    azimuth_deg  = 90.0f;
    float    elevation_deg= 45.0f;
    uint32_t vawt_rpm     = 0;
};

// ── Environment snapshot ─────────────────────────────────────
struct EnvSnapshot {
    float lux         = 0.0f;
    bool  raining     = false;
    float temp_c      = 25.0f;   // BME280 (optional)
    float humidity_pct= 0.0f;    // BME280 (optional)
    float pressure_hpa= 0.0f;    // BME280 (optional)
};

// ── Battery snapshot ─────────────────────────────────────────
struct BattSnapshot {
    float    voltage_v    = 0.0f;
    float    current_ma   = 0.0f;   // + charging, – discharging
    float    soc_pct      = 50.0f;
    SocSrc   soc_src      = SocSrc::OCV;
    float    temp_c       = 25.0f;
    float    autonomy_hrs = 0.0f;
    SleepTier tier        = SleepTier::NORMAL;
};

// ── Full telemetry packet (serialised to JSON in comms) ──────
struct TelemetryPacket {
    uint8_t  schema_version = 2;
    char     node_id[16]    = "node01";
    char     fw_version[16] = "0.3.0";
    char     wake_reason[16]= "TIMER";
    uint32_t boot_count     = 0;
    uint32_t uptime_s       = 0;
    uint32_t active_ms      = 0;
    uint32_t next_wake_s    = 300;

    PowerSnapshot   power;
    BattSnapshot    battery;
    HarvestSnapshot harvesting;
    EnvSnapshot     environment;
    FaultFlags      faults;
};

// ── Wake classification ──────────────────────────────────────
enum class WakeReason : uint8_t {
    COLD_BOOT = 0,
    TIMER     = 1,
    EXT0_RAIN = 2,
};

inline const char* wakeReasonName(WakeReason r) {
    switch (r) {
        case WakeReason::COLD_BOOT: return "COLD_BOOT";
        case WakeReason::TIMER:     return "TIMER";
        case WakeReason::EXT0_RAIN: return "RAIN";
        default:                    return "UNKNOWN";
    }
}
