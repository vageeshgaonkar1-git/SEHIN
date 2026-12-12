// ============================================================
//  SEHIN — main.cpp
//  Master cycle sequencer, wake classification, RTC persistence.
//  Owner: Member 4 — Integration, CI & QA
// ============================================================

#include <Arduino.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <driver/gpio.h>
#include <sys/time.h>
#include <math.h>
#include <string.h>

#include "../include/config.h"
#include "../include/pins.h"
#include "../include/types.h"
#include "power/power_monitor.h"
#include "power/bms_guard.h"
#include "power/sleep_mgr.h"
#include "harvesting/solar_tracker.h"
#include "harvesting/wind_monitor.h"
#include "sensors/env_sensors.h"
#include "comms/firebase_client.h"
#include "comms/mqtt_client.h"
#include "ui/oled_display.h"
#include "../lib/core_logic/soc_model.h"
#include "../lib/core_logic/tier_policy.h"

// ── RTC persistent state ─────────────────────────────────────
struct RtcState {
    uint32_t magic;
    uint32_t crc;
    uint32_t boot_count;
    uint32_t uptime_s;
    uint32_t planned_sleep_s;

    // Servo position
    float    az_deg;
    float    el_deg;

    // SOC & energy accumulators
    float    soc_pct;
    float    coulomb_mah;
    uint8_t  soc_src;          // SocSrc enum
    float    solar_mwh;
    float    wind_mwh;

    // Timing (epoch microseconds from RTC slow-clock gettimeofday)
    uint64_t sleep_epoch_us;

    // Power
    float    prev_chg_ma;
    float    prev_solar_mw;
    float    prev_wind_mw;

    // Scheduler & persisted module states
    uint8_t  tier;             // SleepTier enum
    uint8_t  demo_override;    // runtime demo flag
    uint16_t demo_interval_s;  // optional demo wake interval override
    uint8_t  night_count;
    uint8_t  dry_count;
    uint8_t  rain_prev;
    uint8_t  over_temp;
    uint8_t  hibernating;
    uint8_t  home_done_tonight;
    uint8_t  wifi_fail_count;

    // Alert cooldown timestamps (cumulative uptime_s)
    uint32_t last_alert_ts[8];
    uint32_t last_cmd_id;
};

RTC_DATA_ATTR static RtcState rtc;

// ── Module singletons ────────────────────────────────────────
PowerMonitor           g_power;   // extern'd by sleep_mgr.cpp
static BmsGuard        g_bms;
static SleepMgr        g_sleep;
static SolarTracker    g_tracker;
static WindMonitor     g_wind;
static EnvSensors      g_env;
static FirebaseClient  g_fb;
#if ENABLE_MQTT
static SehinMqttClient g_mqtt;
#endif
static OledDisplay     g_oled;
static SocModel        g_soc;
static TierPolicy      g_tier;
static TelemetryPacket g_pkt;

// ── Epoch helper (survives deep sleep via ESP32 RTC clock) ───
static uint64_t rtcEpochUs() {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    return static_cast<uint64_t>(tv.tv_sec) * 1000000ULL +
           static_cast<uint64_t>(tv.tv_usec);
}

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
    g_soc.init(batt_v, BATT_CAPACITY_MAH);
    (void)batt_ma;

    rtc.boot_count        = 1;
    rtc.uptime_s          = 0;
    rtc.planned_sleep_s   = TIER2_INTERVAL_S;
    rtc.az_deg            = PARK_AZ_DEG;
    rtc.el_deg            = PARK_EL_DEG;
    rtc.soc_pct           = g_soc.getSoc();
    rtc.coulomb_mah       = g_soc.getCoulombMah();
    rtc.soc_src           = static_cast<uint8_t>(g_soc.getSocSrc());
    rtc.solar_mwh         = 0.0f;
    rtc.wind_mwh          = 0.0f;
    rtc.prev_chg_ma       = 0.0f;
    rtc.prev_solar_mw     = 0.0f;
    rtc.prev_wind_mw      = 0.0f;
    rtc.tier              = static_cast<uint8_t>(SleepTier::NORMAL);
    rtc.demo_override     = 0;
    rtc.demo_interval_s   = 0;
    rtc.night_count       = 0;
    rtc.dry_count         = 0;
    rtc.rain_prev         = 0;
    rtc.over_temp         = 0;
    rtc.hibernating       = 0;
    rtc.home_done_tonight = 0;
    rtc.wifi_fail_count   = 0;
    rtc.last_cmd_id       = 0;
    rtc.sleep_epoch_us    = rtcEpochUs();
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
        saveRtc();
        g_sleep.armAndSleep(TIER2_INTERVAL_S, false, PIN_RAIN_DO, false);
    }
}

// ── setup() ──────────────────────────────────────────────────
void setup() {
    Serial.begin(115200);
    Serial.println("\n[SEHIN] ======== WAKE ========");
    wdFeed();

    // 0. Release deep-sleep GPIO hold on servo switch (if wired)
    #if PIN_SERVO_SW >= 0
    gpio_hold_dis(static_cast<gpio_num_t>(PIN_SERVO_SW));
    gpio_deep_sleep_hold_dis();
    pinMode(PIN_SERVO_SW, OUTPUT);
    digitalWrite(PIN_SERVO_SW, LOW);
    #endif
    #if PIN_SENS_PWR >= 0
    pinMode(PIN_SENS_PWR, OUTPUT);
    digitalWrite(PIN_SENS_PWR, LOW);
    #endif
    #if PIN_HALL_PWR >= 0
    pinMode(PIN_HALL_PWR, OUTPUT);
    digitalWrite(PIN_HALL_PWR, LOW);
    #endif
    #if PIN_RAIN_PWR >= 0
    pinMode(PIN_RAIN_PWR, OUTPUT);
    digitalWrite(PIN_RAIN_PWR, LOW);
    #endif

    analogSetAttenuation(ADC_11db);

    // 1. Classify wake, validate RTC
    WakeReason wake = classifyWake();
    if (wake != WakeReason::COLD_BOOT) {
        rtc.boot_count++;
    } else {
        rtc.boot_count = 1;
    }
    snprintf(g_pkt.wake_reason, sizeof(g_pkt.wake_reason), "%s", wakeReasonName(wake));
    g_pkt.boot_count = rtc.boot_count;
    Serial.printf("[SEHIN] Wake: %s  Boot#: %lu\n",
                  wakeReasonName(wake), (unsigned long)rtc.boot_count);

    // 2. Initialise buses & sensors; power sensor rails ON
    g_bms.begin();
    g_power.begin();
    g_env.begin();

    #if PIN_SENS_PWR >= 0
    digitalWrite(PIN_SENS_PWR, HIGH);
    #endif
    #if PIN_HALL_PWR >= 0
    digitalWrite(PIN_HALL_PWR, HIGH);
    #endif
    #if PIN_RAIN_PWR >= 0
    digitalWrite(PIN_RAIN_PWR, HIGH);
    #endif
    delay(SENSOR_SETTLE_MS);

    g_bms.startTempConversion();   // async (~750 ms)
    g_wind.beginWindow();          // 1000 ms Hall pulse window

    // Wait for 1000 ms Hall window (also allows BH1750 120 ms & DS18B20 750 ms to finish)
    while (!g_wind.windowComplete()) {
        wdCheck();
        yield();
    }

    // 3. Read all sensors at t ≈ 1000 ms (keep SENS_PWR HIGH until tracker finishes!)
    if (wake != WakeReason::COLD_BOOT) {
        g_env.restore(rtc.rain_prev != 0, rtc.dry_count);
        g_bms.restore(rtc.over_temp != 0, rtc.hibernating != 0);
        g_tracker.restore(rtc.home_done_tonight != 0);
        g_tier.restore(static_cast<SleepTier>(rtc.tier));
    }

    PowerSnapshot snap = g_power.readAll();
    g_env.read(g_pkt.environment);
    g_wind.endWindow(g_pkt.harvesting);

    float batt_temp_c = g_bms.readTemp();
    g_pkt.battery.temp_c = batt_temp_c;

    #if PIN_HALL_PWR >= 0
    digitalWrite(PIN_HALL_PWR, LOW);
    #endif
    #if PIN_RAIN_PWR >= 0
    digitalWrite(PIN_RAIN_PWR, LOW);
    #endif

    // 4. Cold-boot init or restore RTC SOC & integrate sleep window
    float dt_sleep_s = 0.0f;
    if (wake == WakeReason::COLD_BOOT) {
        coldBootInit(snap.batt.voltage_v, snap.batt.current_ma);
    } else {
        g_soc.restore(rtc.soc_pct, rtc.coulomb_mah,
                      static_cast<SocSrc>(rtc.soc_src), BATT_CAPACITY_MAH);

        uint64_t now_epoch = rtcEpochUs();
        if (now_epoch >= rtc.sleep_epoch_us) {
            dt_sleep_s = static_cast<float>(now_epoch - rtc.sleep_epoch_us) / 1e6f;
        } else {
            dt_sleep_s = static_cast<float>(rtc.planned_sleep_s);
        }
        if (dt_sleep_s > static_cast<float>(HIBERNATE_INTERVAL_S * 2UL)) {
            dt_sleep_s = static_cast<float>(rtc.planned_sleep_s);
        }

        float batt_v_ref = (snap.batt.voltage_v > 2.5f) ? snap.batt.voltage_v : 3.7f;
        float i_chg_now_ma = snap.wind.current_ma
                           + 0.85f * snap.solar.power_mw / batt_v_ref;
        g_soc.integrateSleep(rtc.prev_chg_ma, i_chg_now_ma,
                             I_SLEEP_UA, dt_sleep_s);

        // Accumulate harvested energy (mWh) across sleep + active window
        float dt_h = (dt_sleep_s + 1.0f) / 3600.0f;
        rtc.solar_mwh += 0.5f * (rtc.prev_solar_mw + snap.solar.power_mw) * dt_h;
        rtc.wind_mwh  += 0.5f * (rtc.prev_wind_mw  + snap.wind.power_mw)  * dt_h;
        rtc.uptime_s  += static_cast<uint32_t>(dt_sleep_s + 1.0f);
    }

    // 5. Evaluate thermal / cutoff faults & active-window SOC
    g_bms.evaluate(snap, batt_temp_c, g_pkt.faults);
    g_soc.integrateActive(snap.batt.current_ma, 1.0f);

    bool at_rest = fabsf(snap.batt.current_ma) < SOC_REST_MA_THRESH;
    if (at_rest && snap.batt.current_ma >= 0.0f) {
        g_soc.fuseOcv(snap.batt.voltage_v);
    }
    if (snap.batt.voltage_v >= SOC_FULL_V &&
        snap.batt.current_ma > 0.0f && snap.batt.current_ma < SOC_FULL_I_MA) {
        g_soc.anchorFullCharge();
    }

    rtc.soc_pct     = g_soc.getSoc();
    rtc.coulomb_mah = g_soc.getCoulombMah();
    rtc.soc_src     = static_cast<uint8_t>(g_soc.getSocSrc());

    // 6. Night detection
    bool is_night = false;
    if (g_pkt.environment.lux < LUX_NIGHT) {
        if (rtc.night_count < 255) rtc.night_count++;
    } else if (g_pkt.environment.lux >= LUX_NIGHT * 4.0f) {
        rtc.night_count = 0;
    }
    if (rtc.night_count >= NIGHT_CONFIRM_CYCLES) is_night = true;

    // 7. Select sleep tier
    bool hibernating = g_bms.isHibernating() ||
                       (at_rest && snap.batt.voltage_v < BATT_CUTOFF_V);
    SleepTier tier   = g_tier.evaluate(rtc.soc_pct, hibernating, is_night);
    rtc.tier         = static_cast<uint8_t>(tier);
    if (tier >= SleepTier::CRITICAL) {
        g_pkt.faults.low_soc = true;
    }

    // 8. EXT0 rain wake override
    if (wake == WakeReason::EXT0_RAIN) {
        g_pkt.environment.raining = true;
    }

    // 9. Actuate solar tracker (while PIN_SENS_PWR is still HIGH!)
    if (!hibernating) {
        bool can_move = !g_pkt.faults.over_temp &&
                        snap.batt.voltage_v >= SERVO_MIN_BATT_V;
        g_tracker.update(g_pkt.environment, snap, tier,
                         rtc.az_deg, rtc.el_deg, can_move,
                         g_pkt.harvesting.vawt_rpm);
    }
    #if PIN_SENS_PWR >= 0
    digitalWrite(PIN_SENS_PWR, LOW);
    #endif

    // 10. Compute autonomy & populate telemetry packet
    snap.solar_mwh = rtc.solar_mwh;
    snap.wind_mwh  = rtc.wind_mwh;

    float avg_cycle_w = 0.12f; // refine after measuring ENERGY_BUDGET.md
    float autonomy    = (BATT_CAPACITY_MAH * 3.7f / 1000.0f * rtc.soc_pct / 100.0f)
                        / (avg_cycle_w > 0.015f ? avg_cycle_w : 0.015f);

    bool demo = (DEMO_MODE == 1) || (rtc.demo_override == 1);
    uint32_t next_wake_s = g_tier.intervalSeconds(demo, is_night);
    if (demo && rtc.demo_interval_s >= 5) {
        next_wake_s = rtc.demo_interval_s;
    }

    g_pkt.uptime_s                 = rtc.uptime_s + (millis() / 1000UL);
    g_pkt.next_wake_s              = next_wake_s;
    g_pkt.battery.voltage_v        = snap.batt.voltage_v;
    g_pkt.battery.current_ma       = snap.batt.current_ma;
    g_pkt.battery.soc_pct          = rtc.soc_pct;
    g_pkt.battery.soc_src          = g_soc.getSocSrc();
    g_pkt.battery.autonomy_hrs     = autonomy;
    g_pkt.battery.tier             = tier;
    g_pkt.power                    = snap;
    g_pkt.harvesting.azimuth_deg   = rtc.az_deg;
    g_pkt.harvesting.elevation_deg = rtc.el_deg;

    // 11. Hibernate guard — skip OLED & cloud comms
    if (hibernating) {
        Serial.println("[SEHIN] HIBERNATE: battery below cutoff, skipping comms.");
        goto arm_sleep;
    }

    // 12. Optional OLED
    #if ENABLE_OLED
    if (tier <= SleepTier::ECO) {
        g_oled.begin();
        g_oled.update(g_pkt, tier);
    }
    #endif

    // 13. Cloud comms (Option A: Direct Firebase RTDB)
    #if ENABLE_FIREBASE
    {
        bool skip_comms = (rtc.wifi_fail_count >= WIFI_FAIL_BACKOFF) &&
                          (rtc.boot_count % 2 != 0);
        if (!skip_comms) {
            g_pkt.active_ms = millis();
            bool reset_energy = false;
            RemoteCmd cmd = RemoteCmd::NONE;

            bool ok = g_fb.publishCycle(g_pkt, rtc.last_cmd_id,
                                        rtc.last_alert_ts,
                                        rtc.demo_override,
                                        rtc.demo_interval_s,
                                        reset_energy, cmd);
            if (!ok) {
                if (rtc.wifi_fail_count < 255) rtc.wifi_fail_count++;
                g_pkt.faults.wifi_degraded = (rtc.wifi_fail_count >= WIFI_FAIL_BACKOFF);
            } else {
                rtc.wifi_fail_count = 0;
            }

            if (reset_energy) {
                rtc.solar_mwh = 0.0f;
                rtc.wind_mwh  = 0.0f;
                Serial.println("[SEHIN] Energy accumulators reset via Firebase");
            }

            if (cmd == RemoteCmd::PARK) {
                g_tracker.park();
                rtc.az_deg = PARK_AZ_DEG;
                rtc.el_deg = PARK_EL_DEG;
            } else if (cmd == RemoteCmd::FORCE_TRACK) {
                bool can_move = !g_pkt.faults.over_temp &&
                                snap.batt.voltage_v >= SERVO_MIN_BATT_V;
                #if PIN_SENS_PWR >= 0
                digitalWrite(PIN_SENS_PWR, HIGH);
                delay(SENSOR_SETTLE_MS);
                #endif
                g_tracker.update(g_pkt.environment, snap, SleepTier::FULL,
                                 rtc.az_deg, rtc.el_deg, can_move,
                                 g_pkt.harvesting.vawt_rpm);
                #if PIN_SENS_PWR >= 0
                digitalWrite(PIN_SENS_PWR, LOW);
                #endif
            } else if (cmd == RemoteCmd::REBOOT) {
                rtc.sleep_epoch_us = rtcEpochUs();
                saveRtc();
                ESP.restart();
            }
        }
    }
    #elif ENABLE_MQTT
    {
        bool skip_comms = (rtc.wifi_fail_count >= WIFI_FAIL_BACKOFF) &&
                          (rtc.boot_count % 2 != 0);
        if (!skip_comms) {
            g_pkt.active_ms = millis();
            bool ok = g_mqtt.publishCycle(g_pkt, rtc.last_cmd_id,
                                          rtc.last_alert_ts,
                                          rtc.demo_override);
            if (!ok) {
                if (rtc.wifi_fail_count < 255) rtc.wifi_fail_count++;
                g_pkt.faults.wifi_degraded = (rtc.wifi_fail_count >= WIFI_FAIL_BACKOFF);
            } else {
                rtc.wifi_fail_count = 0;
            }
        }
    }
    #endif

arm_sleep:
    // 14. Persist all state for next wake & enter deep sleep
    float batt_v_ref    = (snap.batt.voltage_v > 2.5f) ? snap.batt.voltage_v : 3.7f;
    rtc.prev_chg_ma     = snap.wind.current_ma
                        + 0.85f * snap.solar.power_mw / batt_v_ref;
    rtc.prev_solar_mw   = snap.solar.power_mw;
    rtc.prev_wind_mw    = snap.wind.power_mw;
    rtc.rain_prev       = g_env.rainPrev() ? 1 : 0;
    rtc.dry_count       = g_env.dryCount();
    rtc.over_temp       = g_bms.isOverTemp() ? 1 : 0;
    rtc.hibernating     = g_bms.isHibernating() ? 1 : 0;
    rtc.home_done_tonight = g_tracker.homeDoneTonight() ? 1 : 0;
    rtc.planned_sleep_s = next_wake_s;
    rtc.uptime_s       += (millis() / 1000UL);
    rtc.sleep_epoch_us  = rtcEpochUs();
    saveRtc();

    bool plate_dry = !g_pkt.environment.raining;
    g_sleep.armAndSleep(next_wake_s, ENABLE_RAIN_EXT0 && plate_dry,
                        PIN_RAIN_DO, is_night);
}

void loop() {
    // Deep-sleep firmware never reaches loop().
}
