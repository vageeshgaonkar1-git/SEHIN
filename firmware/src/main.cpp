// ============================================================
//  SEHIN — main.cpp
//  Master cycle sequencer, wake classification, RTC persistence.
//  Owner: Member 4 — Integration, CI & QA
// ============================================================

#include <Arduino.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <driver/gpio.h>

#include "../include/config.h"
#include "../include/pins.h"
#include "../include/types.h"
#include "power/power_monitor.h"
#include "power/bms_guard.h"
#include "power/sleep_mgr.h"
#include "harvesting/solar_tracker.h"
#include "harvesting/wind_monitor.h"
#include "sensors/env_sensors.h"
#include "comms/mqtt_client.h"
#include "ui/oled_display.h"
#include "../lib/core_logic/soc_model.h"
#include "../lib/core_logic/tier_policy.h"

// ── RTC persistent state ─────────────────────────────────────
struct RtcState {
    uint32_t magic;
    uint32_t crc;
    uint32_t boot_count;

    // Servo position
    float    az_deg;
    float    el_deg;

    // SOC
    float    soc_pct;
    float    coulomb_mah;
    uint8_t  soc_src;        // SocSrc enum

    // Timing
    uint64_t sleep_start_us; // RTC timer at sleep entry

    // Power
    float    prev_chg_ma;

    // Scheduler state
    uint8_t  tier;           // SleepTier enum
    uint8_t  demo_override;  // runtime demo flag
    uint8_t  night_count;
    uint8_t  dry_count;
    uint8_t  wifi_fail_count;

    // Alert cooldown timestamps (seconds since boot)
    uint32_t last_alert_ts[8];
    uint16_t last_cmd_id;
};

RTC_DATA_ATTR static RtcState rtc;

// ── Module singletons ────────────────────────────────────────
static PowerMonitor   g_power;
static BmsGuard       g_bms;
static SleepMgr       g_sleep;
static SolarTracker   g_tracker;
static WindMonitor    g_wind;
static EnvSensors     g_env;
static SehinMqttClient g_mqtt;
static OledDisplay    g_oled;
static SocModel       g_soc;
static TierPolicy     g_tier;
static TelemetryPacket g_pkt;

// ── CRC32 for RTC validation ─────────────────────────────────
static uint32_t crc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int j = 0; j < 8; j++) crc = (crc >> 1) ^ (0xEDB88320 & -(crc & 1));
    }
    return ~crc;
}

static bool rtcValid() {
    if (rtc.magic != RTC_MAGIC) return false;
    uint32_t saved = rtc.crc;
    rtc.crc = 0;
    uint32_t calc = crc32(reinterpret_cast<uint8_t*>(&rtc), sizeof(rtc));
    rtc.crc = saved;
    return calc == saved;
}

static void saveRtc() {
    rtc.magic = RTC_MAGIC;
    rtc.crc   = 0;
    rtc.crc   = crc32(reinterpret_cast<uint8_t*>(&rtc), sizeof(rtc));
}

// ── Wake classification ──────────────────────────────────────
static WakeReason classifyWake() {
    esp_reset_reason_t rst = esp_reset_reason();
    if (rst == ESP_RST_POWERON || rst == ESP_RST_BROWNOUT ||
        rst == ESP_RST_PANIC   || rst == ESP_RST_WDT || !rtcValid()) {
        return WakeReason::COLD_BOOT;
    }
    auto cause = esp_sleep_get_wakeup_cause();
    if (cause == ESP_SLEEP_WAKEUP_EXT0) return WakeReason::EXT0_RAIN;
    return WakeReason::TIMER;
}

// ── Cold-boot initialisation ─────────────────────────────────
static void coldBootInit(float batt_v, float batt_ma) {
    rtc.boot_count      = 0;
    rtc.az_deg          = PARK_AZ_DEG;
    rtc.el_deg          = PARK_EL_DEG;
    rtc.soc_pct         = SocModel::ocvToSoc(batt_v);
    rtc.coulomb_mah     = rtc.soc_pct / 100.0f * BATT_CAPACITY_MAH;
    rtc.soc_src         = static_cast<uint8_t>(
                            (fabsf(batt_ma) < SOC_REST_MA_THRESH)
                            ? SocSrc::OCV : SocSrc::OCV);
    rtc.prev_chg_ma     = 0.0f;
    rtc.tier            = static_cast<uint8_t>(SleepTier::NORMAL);
    rtc.demo_override   = 0;
    rtc.night_count     = 0;
    rtc.dry_count       = 0;
    rtc.wifi_fail_count = 0;
    rtc.last_cmd_id     = 0;
    rtc.sleep_start_us  = esp_timer_get_time();
    memset(rtc.last_alert_ts, 0, sizeof(rtc.last_alert_ts));

    if (esp_reset_reason() == ESP_RST_BROWNOUT) {
        g_pkt.faults.brownout = true;
        Serial.println("[SEHIN] Brownout reset detected — BROWNOUT fault flagged");
    }
}

// ── Watchdog: force sleep if cycle takes too long ────────────
static uint32_t g_wdStart = 0;
static void wdFeed() { g_wdStart = millis(); }
static void wdCheck() {
    if ((millis() - g_wdStart) > (ACTIVE_WATCHDOG_S * 1000UL)) {
        Serial.println("[SEHIN] WATCHDOG: cycle too long, forcing sleep!");
        g_sleep.armAndSleep(TIER2_INTERVAL_S, false, 26, false);
    }
}

// ── setup() ──────────────────────────────────────────────────
void setup() {
    Serial.begin(115200);
    Serial.println("\n[SEHIN] ======== WAKE ========");

    wdFeed();

    // 1. Classify wake, validate RTC
    WakeReason wake = classifyWake();
    rtc.boot_count++;
    snprintf(g_pkt.wake_reason, sizeof(g_pkt.wake_reason), "%s", wakeReasonName(wake));
    g_pkt.boot_count = rtc.boot_count;
    Serial.printf("[SEHIN] Wake: %s  Boot#: %lu\n",
                  wakeReasonName(wake), (unsigned long)rtc.boot_count);

    // 2. Power on sensor rails; start DS18B20 async conversion
    g_bms.begin();     // DS18B20 on PIN_DS18B20
    g_power.begin();   // INA3221 on I2C

    digitalWrite(PIN_SENS_PWR, HIGH);
    digitalWrite(PIN_HALL_PWR, HIGH);
    digitalWrite(PIN_RAIN_PWR, HIGH);
    delay(SENSOR_SETTLE_MS);

    g_bms.startTempConversion();      // async — ready after ~750 ms (§5.1)
    g_wind.beginWindow();             // open 1000 ms RPM counting window

    // 3. During Hall window: read INA3221, BH1750, Raindrop, LDRs
    PowerSnapshot snap = g_power.readAll();
    g_env.read(g_pkt.environment);    // BH1750 + raindrop + optional BME280

    // 4. At t≈1000 ms: close Hall window, read DS18B20
    while (!g_wind.windowComplete()) {
        wdCheck();
        yield();
    }
    g_wind.endWindow(g_pkt.harvesting);

    float batt_temp_c = g_bms.readTemp();
    g_pkt.battery.temp_c = batt_temp_c;

    digitalWrite(PIN_HALL_PWR, LOW);
    digitalWrite(PIN_RAIN_PWR, LOW);
    digitalWrite(PIN_SENS_PWR, LOW);

    // 5. Cold-boot init or restore RTC state
    if (wake == WakeReason::COLD_BOOT) {
        coldBootInit(snap.batt.voltage_v, snap.batt.current_ma);
    } else {
        // Restore SOC model state
        g_soc.init(snap.batt.voltage_v, BATT_CAPACITY_MAH);
        // Integrate sleep window
        uint64_t now_us       = esp_timer_get_time();
        float    dt_sleep_s   = (now_us - rtc.sleep_start_us) / 1e6f;
        float    i_chg_now_ma = snap.wind.current_ma
                              + 0.85f * snap.solar.power_mw
                                / (snap.batt.voltage_v > 0 ? snap.batt.voltage_v : 3.7f);
        g_soc.integrateSleep(rtc.prev_chg_ma, i_chg_now_ma,
                              I_SLEEP_UA, dt_sleep_s);
    }

    // 6. Evaluate thermal / cutoff faults
    g_bms.evaluate(snap, batt_temp_c, g_pkt.faults);

    // 7. Integrate active window
    g_soc.integrateActive(snap.batt.current_ma, 1.0f);

    // 8. OCV fusion when at rest
    bool at_rest = fabsf(snap.batt.current_ma) < SOC_REST_MA_THRESH;
    if (at_rest && snap.batt.current_ma >= 0.0f) {
        // Not charging — safe to fuse
        g_soc.fuseOcv(snap.batt.voltage_v);
    }
    // Full-charge anchor
    if (snap.batt.voltage_v >= SOC_FULL_V &&
        snap.batt.current_ma > 0 && snap.batt.current_ma < SOC_FULL_I_MA) {
        g_soc.anchorFullCharge();
    }

    // Store updated SOC back to RTC
    rtc.soc_pct     = g_soc.getSoc();
    rtc.coulomb_mah = g_soc.getCoulombMah();
    rtc.soc_src     = static_cast<uint8_t>(g_soc.getSocSrc());

    // 9. Night detection
    bool is_night = false;
    if (g_pkt.environment.lux < LUX_NIGHT) {
        rtc.night_count++;
    } else if (g_pkt.environment.lux >= LUX_NIGHT * 4.0f) {
        rtc.night_count = 0;
    }
    if (rtc.night_count >= NIGHT_CONFIRM_CYCLES) is_night = true;

    // 10. Select tier
    bool hibernating = (at_rest && snap.batt.voltage_v < BATT_CUTOFF_V);
    SleepTier tier   = g_tier.evaluate(rtc.soc_pct, hibernating, is_night);
    rtc.tier         = static_cast<uint8_t>(tier);

    // 11. Compute load_mw and autonomy
    snap.solar_share_pct = (snap.solar.power_mw + snap.wind.power_mw > 0.1f)
        ? 100.0f * snap.solar.power_mw / (snap.solar.power_mw + snap.wind.power_mw)
        : 0.0f;
    snap.wind_share_pct  = 100.0f - snap.solar_share_pct;
    float load_mw = 0.85f * snap.solar.power_mw + snap.wind.power_mw
                    - fabsf(snap.batt.current_ma) * snap.batt.voltage_v;
    snap.load_mw  = load_mw > 0 ? load_mw : 0;

    float avg_cycle_w = 0.12f; // placeholder; refine with ENERGY_BUDGET.md
    float autonomy    = (BATT_CAPACITY_MAH * 3.7f / 1000.0f * rtc.soc_pct / 100.0f)
                        / (avg_cycle_w > 0.015f ? avg_cycle_w : 0.015f);

    // Fill battery snapshot
    g_pkt.battery.voltage_v   = snap.batt.voltage_v;
    g_pkt.battery.current_ma  = snap.batt.current_ma;
    g_pkt.battery.soc_pct     = rtc.soc_pct;
    g_pkt.battery.soc_src     = g_soc.getSocSrc();
    g_pkt.battery.autonomy_hrs= autonomy;
    g_pkt.battery.tier        = tier;
    g_pkt.power               = snap;

    // Fill harvesting positions from RTC
    g_pkt.harvesting.azimuth_deg   = rtc.az_deg;
    g_pkt.harvesting.elevation_deg = rtc.el_deg;

    bool demo = (DEMO_MODE == 1) || (rtc.demo_override == 1);
    uint32_t next_wake_s = g_tier.intervalSeconds(demo);
    g_pkt.next_wake_s = next_wake_s;

    // 12. Hibernate guard — skip actuate/comms
    if (hibernating) {
        Serial.println("[SEHIN] HIBERNATE: battery below cutoff, skipping comms.");
        goto arm_sleep;
    }

    // 13. EXT0 rain wake
    if (wake == WakeReason::EXT0_RAIN) {
        g_pkt.environment.raining = true;
        g_tracker.park();
        // Alert is sent in comms step
    }

    // 14. Actuate tracker
    {
        bool can_move = !g_pkt.faults.over_temp &&
                        snap.batt.voltage_v >= SERVO_MIN_BATT_V &&
                        !hibernating;
        g_tracker.update(g_pkt.environment, snap, tier,
                         rtc.az_deg, rtc.el_deg, can_move);
        g_pkt.harvesting.azimuth_deg   = rtc.az_deg;
        g_pkt.harvesting.elevation_deg = rtc.el_deg;
    }

    // 15. Optional OLED
    #if ENABLE_OLED
    if (tier <= SleepTier::ECO) {
        g_oled.begin();
        g_oled.update(g_pkt, tier);
    }
    #endif

    // 16. Comms
    #if ENABLE_MQTT
    {
        bool skip_comms = (rtc.wifi_fail_count >= WIFI_FAIL_BACKOFF) &&
                          (rtc.boot_count % 2 != 0);
        if (!skip_comms) {
            uint32_t active_ms = millis();
            bool ok = g_mqtt.publishCycle(g_pkt, rtc.last_cmd_id,
                                           rtc.last_alert_ts,
                                           rtc.demo_override);
            if (!ok) {
                rtc.wifi_fail_count++;
                g_pkt.faults.wifi_degraded = (rtc.wifi_fail_count >= WIFI_FAIL_BACKOFF);
            } else {
                rtc.wifi_fail_count = 0;
            }
            g_pkt.active_ms = millis() - active_ms;
        }
    }
    #endif

arm_sleep:
    // 17. Store prev_chg_ma for next sleep integration
    rtc.prev_chg_ma = snap.wind.current_ma
                    + 0.85f * snap.solar.power_mw
                      / (snap.batt.voltage_v > 0 ? snap.batt.voltage_v : 3.7f);

    // 18. Save RTC state and sleep
    rtc.sleep_start_us = esp_timer_get_time();
    saveRtc();

    bool plate_dry = !g_pkt.environment.raining;
    g_sleep.armAndSleep(next_wake_s, ENABLE_RAIN_EXT0 && plate_dry,
                        PIN_RAIN_DO, is_night);
}

void loop() {
    // Deep-sleep firmware never reaches loop().
}
