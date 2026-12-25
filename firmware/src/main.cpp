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
#include <Wire.h>

#include "../include/config.h"
#include "../include/pins.h"
#include "../include/types.h"
#include "../include/bench.h"
#include "power/power_monitor.h"
#include "power/bms_guard.h"
#include "power/sleep_mgr.h"
#include "harvesting/solar_tracker.h"
#include "harvesting/wind_monitor.h"
#include "harvesting/live_tracker.h"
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
    uint32_t last_alert_ts[12];
    uint32_t last_cmd_id;

    // Live tracker (LDR) calibration, kept across deep sleep
    float    trk_gain;

    // Cached DHT22 & hardware health state for tamper / removal detection
    uint8_t  dht_valid;
    float    dht_temp_c;
    float    dht_hum_pct;
    uint8_t  prev_batt_present;
    uint8_t  prev_sensors_ok;

    // Charging milestone tracking (25 / 50 / 75 / 100%)
    uint8_t  last_milestone_pct;
    uint32_t last_milestone_uptime_s;
    uint32_t last_milestone_dur_s;
    uint32_t dur_25_50_s;
    uint32_t dur_50_75_s;
    uint32_t dur_75_100_s;
};

RTC_DATA_ATTR static RtcState rtc;

// ── Module singletons ────────────────────────────────────────
PowerMonitor           g_power;   // extern'd by sleep_mgr.cpp
static BmsGuard        g_bms;
static SleepMgr        g_sleep;
static SolarTracker    g_tracker;
#if LIVE_TRACKER
static LiveTracker     g_live;
#endif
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
    #if BENCH_CONTINUOUS
    static bool s_ran_once = false;
    if (s_ran_once) return WakeReason::TIMER;   // later cycles continue from saved state
    s_ran_once = true;
    #endif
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
    rtc.trk_gain          = 1.0f;
    rtc.dht_valid         = 0;
    rtc.dht_temp_c        = 25.0f;
    rtc.dht_hum_pct       = 0.0f;
    rtc.prev_batt_present = (batt_v >= 2.5f) ? 1 : 0;
    rtc.prev_sensors_ok   = (g_power.isReady() && g_env.bh1750Ok()) ? 1 : 0;

    // Seed initial charging milestone from starting OCV SOC
    float init_soc = g_soc.getSoc();
    rtc.last_milestone_pct = (init_soc >= 99.5f) ? 100 :
                             (init_soc >= 75.0f) ? 75  :
                             (init_soc >= 50.0f) ? 50  :
                             (init_soc >= 25.0f) ? 25  : 0;
    rtc.last_milestone_uptime_s = 0;
    rtc.last_milestone_dur_s    = 0;
    rtc.dur_25_50_s             = 0;
    rtc.dur_50_75_s             = 0;
    rtc.dur_75_100_s            = 0;
    rtc.sleep_epoch_us          = rtcEpochUs();
    memset(rtc.last_alert_ts, 0, sizeof(rtc.last_alert_ts));

    if (esp_reset_reason() == ESP_RST_BROWNOUT) {
        g_pkt.faults.brownout = true;
        Serial.println("[SEHIN] Brownout reset detected — BROWNOUT fault flagged");
    }
}

// ── Watchdog: force sleep if cycle takes too long ────────────
static uint32_t g_cycleT0 = 0;   // millis() at the start of this cycle
static inline uint32_t cycMs() { return millis() - g_cycleT0; }
static uint32_t g_wdStart = 0;
static void wdFeed() { g_wdStart = millis(); }
static void wdCheck() {
    if ((millis() - g_wdStart) > (ACTIVE_WATCHDOG_S * 1000UL)) {
        Serial.println("[SEHIN] WATCHDOG: cycle too long, forcing sleep!");
        saveRtc();
        g_sleep.armAndSleep(TIER2_INTERVAL_S, false, PIN_RAIN_DO, false);
    }
}

// ── Bench: one-screen sensor health report (serial monitor) ──
#if BENCH_CONTINUOUS
static bool i2cPresent(uint8_t addr) {
    Wire.beginTransmission(addr);
    return Wire.endTransmission() == 0;
}
static const char* okStr(bool ok) { return ok ? "OK  " : "FAIL"; }

static void printSensorCheck(const PowerSnapshot& snap) {
    const EnvSnapshot& e = g_pkt.environment;

    bool inaOk  = i2cPresent(I2C_ADDR_INA3221);
    bool luxOk  = i2cPresent(I2C_ADDR_BH1750);
    bool oledOk = i2cPresent(I2C_ADDR_OLED);
    bool dhtOk  = !isnan(e.temp_c) && !isnan(e.humidity_pct) &&
                  e.humidity_pct > 0.5f && e.temp_c > -40.0f && e.temp_c < 80.0f;
    float bt    = g_pkt.battery.temp_c;
    bool dsOk   = (bt > -100.0f && bt < 125.0f);          // -127 = sensor not found

    Serial.println("------------------ SENSOR CHECK ------------------");
    Serial.printf("INA3221 (0x40)   : %s | Solar %.2f V %.1f mA %.1f mW | Wind %.2f V %.1f mA %.1f mW | Batt %.3f V %.1f mA\n",
                  okStr(inaOk),
                  snap.solar.voltage_v, snap.solar.current_ma, snap.solar.power_mw,
                  snap.wind.voltage_v,  snap.wind.current_ma,  snap.wind.power_mw,
                  snap.batt.voltage_v,  snap.batt.current_ma);
    Serial.printf("Wind raw (GPIO39): ----  | %.3f V   Hall RPM: %lu\n",
                  snap.wind_raw_v, (unsigned long)g_pkt.harvesting.vawt_rpm);
    Serial.printf("BH1750  (0x23)   : %s | %.1f lux\n", okStr(luxOk), e.lux);
    Serial.printf("DHT22   (GPIO16) : %s | %.1f C   %.1f %%RH\n", okStr(dhtOk), e.temp_c, e.humidity_pct);
    if (dsOk) Serial.printf("DS18B20 (GPIO4)  : %s | %.1f C (battery)\n", okStr(true), bt);
    else      Serial.printf("DS18B20 (GPIO4)  : %s | not found (reads %.0f) - check DATA/VCC/GND\n", okStr(false), bt);
    Serial.printf("Rain    (GPIO17) : ---- | %s\n", e.raining ? "RAINING" : "dry");
    #if LIVE_TRACKER
    {
        int rf = analogRead(TRK_PIN_LDR_FRONT), rb = analogRead(TRK_PIN_LDR_BACK);
        bool ldrOk = (rf > 5 && rf < 4090 && rb > 5 && rb < 4090);   // stuck at a rail = not connected
        Serial.printf("LDR     (32 / 33): %s | front raw %d   back raw %d\n", okStr(ldrOk), rf, rb);
        Serial.printf("Tracker          : ---- | F=%.0f B=%.0f diff=%+.2f %s | servo=%.0f tilt=%+.1f\n",
                      g_live.frontLight(), g_live.backLight(), g_live.diff(),
                      g_live.holding() ? "(equal - holding)" : "(tracking)",
                      g_live.servoAngle(), g_live.tiltDeg());
    }
    #endif
    Serial.printf("OLED    (0x3C)   : %s\n", okStr(oledOk));
    Serial.println("--------------------------------------------------");
}
#endif

// ── Cycle runner ─────────────────────────────────────────────
static void runCycle() {
    g_cycleT0 = millis();
    #if BENCH_CONTINUOUS
    g_pkt = TelemetryPacket();      // fresh packet each cycle (no stale faults)
    #endif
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

    #if !ENABLE_SOLAR_TRACKER && !LIVE_TRACKER
    pinMode(PIN_SERVO_AZ, INPUT);   // keep disconnected servo pin high-Z (zero PWM noise)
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
        g_env.restoreDht(rtc.dht_valid != 0, rtc.dht_temp_c, rtc.dht_hum_pct);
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
        float i_chg_now_ma = (WIND_CHARGES_BATTERY ? snap.wind.current_ma : 0.0f)
                           + 0.85f * snap.solar.power_mw / batt_v_ref;
        g_soc.integrateSleep(rtc.prev_chg_ma, i_chg_now_ma,
                             I_SLEEP_UA, dt_sleep_s);

        // Accumulate harvested energy (mWh) across sleep + active window
        float dt_h = (dt_sleep_s + 1.0f) / 3600.0f;
        rtc.solar_mwh += 0.5f * (rtc.prev_solar_mw + snap.solar.power_mw) * dt_h;
        rtc.wind_mwh  += 0.5f * (rtc.prev_wind_mw  + snap.wind.power_mw)  * dt_h;
        rtc.uptime_s  += static_cast<uint32_t>(dt_sleep_s + 1.0f);
    }

    // 5. Evaluate thermal / cutoff / removal / tamper / climate faults
    g_bms.evaluate(snap, batt_temp_c, g_pkt.faults);

    // Battery presence & removal / tamper check
    if (snap.batt.voltage_v >= 2.5f) {
        rtc.prev_batt_present = 1;
    } else if (snap.batt.voltage_v < BATT_REMOVED_V) {
        if (rtc.prev_batt_present == 1) {
            g_pkt.faults.batt_removed = true;
            g_pkt.faults.tamper       = true;  // previously present cell vanished
        } else {
            #if BENCH_TEST
            g_pkt.faults.batt_removed = false; // USB-only bench without battery
            #else
            g_pkt.faults.batt_removed = true;
            #endif
        }
    }

    // Sensor bus tamper check (I2C sensor dropped after previously working)
    bool sensors_ok_now = g_power.isReady() && g_env.bh1750Ok();
    if (rtc.prev_sensors_ok == 1 && !sensors_ok_now) {
        g_pkt.faults.tamper       = true;
        g_pkt.faults.sensor_fault = true;
    }
    if (sensors_ok_now) rtc.prev_sensors_ok = 1;

    // Extreme ambient climate checks from DHT22
    if (g_env.hasValidDht()) {
        if (g_pkt.environment.humidity_pct > ENV_HUM_MAX_PCT ||
            g_pkt.environment.humidity_pct < ENV_HUM_MIN_PCT) {
            g_pkt.faults.extreme_humidity = true;
        }
        if (g_pkt.environment.temp_c > ENV_TEMP_MAX_C) {
            g_pkt.faults.over_temp = true;
        } else if (g_pkt.environment.temp_c < ENV_TEMP_MIN_C) {
            g_pkt.faults.cold_charge = true;
        }
    }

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

    // 7. Select sleep tier & detect transitions
    uint8_t prev_tier_num = rtc.tier;
    bool hibernating = g_bms.isHibernating() ||
                       (at_rest && snap.batt.voltage_v < BATT_CUTOFF_V);
    #if BENCH_TEST
    hibernating = false;            // ignore low-battery cutoff during bench testing
    #endif
    SleepTier tier   = g_tier.evaluate(rtc.soc_pct, hibernating, is_night);
    #if BENCH_TEST
    tier = SleepTier::FULL;         // keep OLED and comms enabled
    #endif
    rtc.tier         = static_cast<uint8_t>(tier);
    if (wake != WakeReason::COLD_BOOT && rtc.tier != prev_tier_num) {
        g_pkt.tier_changed = true;
        g_pkt.prev_tier    = prev_tier_num;
    }
    if (tier >= SleepTier::CRITICAL) {
        g_pkt.faults.low_soc = true;
    }

    // 7b. Charging milestone tracker (25% -> 50% -> 75% -> 100%)
    uint32_t now_uptime_s = rtc.uptime_s + (cycMs() / 1000UL);
    g_pkt.charging.newly_reached_pct = 0;
    if (!g_pkt.faults.batt_removed && snap.batt.voltage_v >= 2.5f) {
        uint8_t cur_band = (rtc.soc_pct >= 99.5f) ? 100 :
                           (rtc.soc_pct >= 75.0f) ? 75  :
                           (rtc.soc_pct >= 50.0f) ? 50  :
                           (rtc.soc_pct >= 25.0f) ? 25  : 0;
        if (snap.batt.current_ma > 5.0f && cur_band > rtc.last_milestone_pct) {
            uint8_t next_m = (rtc.last_milestone_pct == 0)  ? 25  :
                             (rtc.last_milestone_pct == 25) ? 50  :
                             (rtc.last_milestone_pct == 50) ? 75  : 100;
            if (cur_band >= next_m) {
                uint32_t dur = (now_uptime_s >= rtc.last_milestone_uptime_s)
                               ? (now_uptime_s - rtc.last_milestone_uptime_s) : 0;
                rtc.last_milestone_dur_s = dur;
                if (next_m == 50)       rtc.dur_25_50_s  = dur;
                else if (next_m == 75)  rtc.dur_50_75_s  = dur;
                else if (next_m == 100) rtc.dur_75_100_s = dur;
                rtc.last_milestone_pct      = next_m;
                rtc.last_milestone_uptime_s = now_uptime_s;
                g_pkt.charging.newly_reached_pct = next_m;
            }
        } else if (rtc.soc_pct < (float)rtc.last_milestone_pct - 5.0f) {
            // Battery discharged below milestone band — arm for next recharge
            rtc.last_milestone_pct      = cur_band;
            rtc.last_milestone_uptime_s = now_uptime_s;
        }
    }
    g_pkt.charging.last_milestone_pct = rtc.last_milestone_pct;
    g_pkt.charging.last_duration_s    = rtc.last_milestone_dur_s;
    g_pkt.charging.dur_25_50_s        = rtc.dur_25_50_s;
    g_pkt.charging.dur_50_75_s        = rtc.dur_50_75_s;
    g_pkt.charging.dur_75_100_s       = rtc.dur_75_100_s;

    // 8. EXT0 rain wake override
    if (wake == WakeReason::EXT0_RAIN) {
        g_pkt.environment.raining = true;
    }

    // 9. Actuate solar tracker (while PIN_SENS_PWR is still HIGH!)
    #if !LIVE_TRACKER
    if (!hibernating) {
        bool can_move = !g_pkt.faults.over_temp &&
                        snap.batt.voltage_v >= SERVO_MIN_BATT_V;
        g_tracker.update(g_pkt.environment, snap, tier,
                         rtc.az_deg, rtc.el_deg, can_move,
                         g_pkt.harvesting.vawt_rpm);
    }
    #else
    // 9b. LDR light tracker (front/back tilt)
    if (!hibernating) {
        static bool s_trk_started = false;
        if (!s_trk_started) {
            g_live.begin(wake == WakeReason::COLD_BOOT, rtc.el_deg, rtc.trk_gain);
            #if BENCH_CONTINUOUS
            g_live.startTask();            // always-awake build: track in the background
            #endif
            s_trk_started = true;
        }
        g_live.setEnabled(BENCH_TEST || snap.batt.voltage_v >= SERVO_MIN_BATT_V);
        g_live.setRaining(g_pkt.environment.raining);
        #if !BENCH_CONTINUOUS
        if (!g_pkt.environment.raining && !g_live.isParked()) {
            g_live.trackFor(TRK_BURST_MS); // sleep build: track briefly when dry
        }
        g_live.detach();                   // stop servo pulses before deep sleep
        s_trk_started = false;             // re-attach on the next wake
        #endif
        rtc.az_deg      = 0.0f;
        rtc.el_deg      = g_live.tiltDeg();    // panel tilt vs horizontal (+ = forward)
        rtc.trk_gain    = g_live.gain();
    }
    #endif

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

    g_pkt.uptime_s                 = rtc.uptime_s + (cycMs() / 1000UL);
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

    #if BENCH_CONTINUOUS
    printSensorCheck(snap);
    #endif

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
        #if BENCH_CONTINUOUS
        {
            static uint32_t s_cyc = 0;
            if ((s_cyc++ % BENCH_UPLOAD_EVERY) != 0) skip_comms = true;
        }
        #endif
        if (!skip_comms) {
            g_pkt.active_ms = cycMs();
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
                #if LIVE_TRACKER
                g_live.parkHorizontal();
                rtc.el_deg = g_live.tiltDeg();
                #elif ENABLE_SOLAR_TRACKER
                g_tracker.park();
                rtc.az_deg = PARK_AZ_DEG;
                rtc.el_deg = PARK_EL_DEG;
                #else
                Serial.println("[SEHIN] Remote PARK ignored (tracker disabled)");
                #endif
            } else if (cmd == RemoteCmd::FORCE_TRACK) {
                bool can_move = !g_pkt.faults.over_temp &&
                                snap.batt.voltage_v >= SERVO_MIN_BATT_V;
                #if PIN_SENS_PWR >= 0
                digitalWrite(PIN_SENS_PWR, HIGH);
                delay(SENSOR_SETTLE_MS);
                #endif
                #if LIVE_TRACKER
                (void)can_move;
                g_live.setRaining(false);
                #else
                g_tracker.update(g_pkt.environment, snap, SleepTier::FULL,
                                 rtc.az_deg, rtc.el_deg, can_move,
                                 g_pkt.harvesting.vawt_rpm);
                #endif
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
            g_pkt.active_ms = cycMs();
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
    rtc.prev_chg_ma     = (WIND_CHARGES_BATTERY ? snap.wind.current_ma : 0.0f)
                        + 0.85f * snap.solar.power_mw / batt_v_ref;
    rtc.prev_solar_mw   = snap.solar.power_mw;
    rtc.prev_wind_mw    = snap.wind.power_mw;
    rtc.rain_prev       = g_env.rainPrev() ? 1 : 0;
    rtc.dry_count       = g_env.dryCount();
    rtc.dht_valid       = g_env.hasValidDht() ? 1 : 0;
    rtc.dht_temp_c      = g_env.lastTempC();
    rtc.dht_hum_pct     = g_env.lastHumPct();
    rtc.over_temp       = g_bms.isOverTemp() ? 1 : 0;
    rtc.hibernating     = g_bms.isHibernating() ? 1 : 0;
    rtc.home_done_tonight = g_tracker.homeDoneTonight() ? 1 : 0;
    rtc.planned_sleep_s = next_wake_s;
    rtc.uptime_s       += (cycMs() / 1000UL);
    rtc.sleep_epoch_us  = rtcEpochUs();
    saveRtc();

    #if BENCH_CONTINUOUS
    while ((millis() - g_cycleT0) < BENCH_PERIOD_MS) {
        #if LIVE_TRACKER
        g_live.handleSerial();      // tracker test commands: d b f c h p + -
        #endif
        delay(10);
    }
    return;                         // back to loop(): Wi-Fi stays connected
    #endif

    bool plate_dry = !g_pkt.environment.raining;
    g_sleep.armAndSleep(next_wake_s, ENABLE_RAIN_EXT0 && plate_dry,
                        PIN_RAIN_DO, is_night);
}

void setup() {
    Serial.begin(115200);
    #if !BENCH_CONTINUOUS
    runCycle();                     // normal build: one cycle, then deep sleep
    #endif
}

void loop() {
    #if BENCH_CONTINUOUS
    runCycle();                     // bench build: repeat forever, no deep sleep
    #endif
}
