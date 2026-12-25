// ============================================================
//  SEHIN — sleep_mgr.cpp
// ============================================================

#include <Wire.h>
#include "sleep_mgr.h"
#include <Arduino.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include "../../include/pins.h"
#include "../../include/config.h"
#include "../power/power_monitor.h"

extern PowerMonitor g_power;   // defined in main.cpp

[[noreturn]]
void SleepMgr::armAndSleep(uint32_t interval_s, bool use_ext0,
                             uint8_t ext0_pin, bool is_night) {
    Serial.printf("[SLEEP] Arming: %lu s  EXT0=%d\n",
                  (unsigned long)interval_s, (int)use_ext0);
    Serial.flush();

    // ── Put I2C sensors to sleep ─────────────────────────────
    g_power.powerDown();     // INA3221
    // BH1750 power-down: write 0x00 to its address
    Wire.beginTransmission(I2C_ADDR_BH1750);
    Wire.write(0x00);  // power-down opcode
    Wire.endTransmission();

    // ── Set Hall pin to plain INPUT (no pull-up during sleep) ─
    pinMode(PIN_HALL_DO, INPUT);

    // ── Drive servo-rail LOW and hold through deep sleep ─────
    #if PIN_SERVO_SW >= 0
    gpio_set_level(static_cast<gpio_num_t>(PIN_SERVO_SW), 0);
    gpio_hold_en(static_cast<gpio_num_t>(PIN_SERVO_SW));
    gpio_deep_sleep_hold_en();
    #endif

    // ── Set servo signal pins to INPUT (high-Z) ───────────────
    pinMode(PIN_SERVO_AZ, INPUT);
    #if ENABLE_DUAL_AXIS
    pinMode(PIN_SERVO_EL, INPUT);
    #endif

    // ── Ensure switched sensor-power pins (if wired) are LOW ──
    #if PIN_SENS_PWR >= 0
    digitalWrite(PIN_SENS_PWR, LOW);
    #endif
    #if PIN_HALL_PWR >= 0
    digitalWrite(PIN_HALL_PWR, LOW);
    #endif
    #if PIN_RAIN_PWR >= 0
    digitalWrite(PIN_RAIN_PWR, LOW);
    #endif

    // ── Configure wake sources ───────────────────────────────
    esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(interval_s) * 1000000ULL);

    if (use_ext0) {
        // Rain plate: active-LOW when wet → wake on LOW
        esp_sleep_enable_ext0_wakeup(static_cast<gpio_num_t>(ext0_pin),
                                     0 /* LOW */);
    } else {
        esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT0);
    }

    // ── RTC peripheral domain ────────────────────────────────
    if (is_night || use_ext0) {
        esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
    } else {
        esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_AUTO);
    }

    Serial.println("[SLEEP] Entering deep sleep…");
    Serial.flush();
    esp_deep_sleep_start();

    // Should never reach here
    while (true) {}
}
