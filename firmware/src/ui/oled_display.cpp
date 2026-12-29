// ============================================================
//  SEHIN — oled_display.cpp
//  Clean 128x64 telemetry screen with header bar, power V/mA,
//  climate (DHT22/BH1750), tilt/rain state, and fault summary.
// ============================================================

#include "oled_display.h"
#include "../../include/config.h"

#if ENABLE_OLED
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "../../include/pins.h"

#define OLED_WIDTH   128
#define OLED_HEIGHT   64
#define OLED_RESET    -1

static Adafruit_SSD1306 g_oled(OLED_WIDTH, OLED_HEIGHT, &Wire, OLED_RESET);

bool OledDisplay::begin() {
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    if (!g_oled.begin(SSD1306_SWITCHCAPVCC, I2C_ADDR_OLED)) {
        Serial.println("[OLED] Not found");
        return false;
    }
    g_oled.clearDisplay();
    g_oled.setTextSize(1);
    g_oled.setTextColor(SSD1306_WHITE);
    g_oled.display();
    Serial.println("[OLED] Ready");
    return true;
}

void OledDisplay::showBooting(const char* status) {
    g_oled.clearDisplay();
    g_oled.fillRect(0, 0, OLED_WIDTH, 12, SSD1306_WHITE);
    g_oled.setTextColor(SSD1306_BLACK);
    g_oled.setTextSize(1);
    g_oled.setCursor(4, 2);
    g_oled.print("SEHIN  v2");

    g_oled.setTextColor(SSD1306_WHITE);
    g_oled.setCursor(0, 22);
    g_oled.println("SEHIN Booting...");
    g_oled.setCursor(0, 36);
    g_oled.println(status ? status : "Initializing...");
    g_oled.display();
}

void OledDisplay::update(const TelemetryPacket& pkt, SleepTier tier) {
    g_oled.clearDisplay();

    // Top inverted header bar (y = 0..9)
    g_oled.fillRect(0, 0, OLED_WIDTH, 10, SSD1306_WHITE);
    g_oled.setTextColor(SSD1306_BLACK);
    g_oled.setCursor(2, 1);
    g_oled.printf("SEHIN T%d", static_cast<int>(tier));
    g_oled.setCursor(66, 1);
    if (pkt.faults.batt_removed)           g_oled.print("NO-BAT!");
    else if (pkt.faults.over_temp)         g_oled.print("HI-TEMP");
    else if (pkt.faults.brownout)          g_oled.print("BROWNOUT");
    else if (tier == SleepTier::HIBERNATE) g_oled.print("LOW-BAT!");
    else                                   g_oled.printf("SOC:%3.0f%%", pkt.battery.soc_pct);

    g_oled.setTextColor(SSD1306_WHITE);

    // Line 1: Battery V, mA, cell temp (or SOC fusion source if DS18B20 not attached)
    g_oled.setCursor(0, 13);
    if (pkt.battery.temp_c > -100.0f && pkt.battery.temp_c < 125.0f) {
        g_oled.printf("BAT %4.2fV %+4.0fmA %2.0fC",
                      pkt.battery.voltage_v, pkt.battery.current_ma, pkt.battery.temp_c);
    } else {
        const char* src4 = (pkt.battery.soc_src == SocSrc::FUSED)   ? "FUSE" :
                           (pkt.battery.soc_src == SocSrc::COULOMB) ? "COUL" : "OCV";
        g_oled.printf("BAT %4.2fV %+4.0fmA %s",
                      pkt.battery.voltage_v, pkt.battery.current_ma, src4);
    }

    // Line 2: Solar V, mA, mW — 21 chars ("SOL 1.10V   0mA   0mW")
    g_oled.setCursor(0, 23);
    g_oled.printf("SOL %4.2fV %3.0fmA %3.0fmW",
                  pkt.power.solar.voltage_v, pkt.power.solar.current_ma, pkt.power.solar.power_mw);

    // Line 3: Wind V, mA, raw V (or RPM if > 0) — 21 chars
    g_oled.setCursor(0, 33);
    if (pkt.harvesting.vawt_rpm > 0) {
        g_oled.printf("WND %4.2fV %3.0fmA %3luR",
                      pkt.power.wind.voltage_v, pkt.power.wind.current_ma,
                      (unsigned long)pkt.harvesting.vawt_rpm);
    } else {
        g_oled.printf("WND %4.2fV %3.0fmA R%.1fV",
                      pkt.power.wind.voltage_v, pkt.power.wind.current_ma, pkt.power.wind_raw_v);
    }

    // Line 4: Climate (DHT22 Temp + Humidity + BH1750 Lux) — 20-21 chars
    g_oled.setCursor(0, 43);
    g_oled.printf("ENV %4.1fC %2.0f%% %4.0flx",
                  pkt.environment.temp_c, pkt.environment.humidity_pct, pkt.environment.lux);

    // Line 5: Tracker tilt, state, boot# / real faults
    g_oled.setCursor(0, 55);
    bool hasRealFault = pkt.faults.over_temp || pkt.faults.batt_removed ||
                        pkt.faults.tamper || pkt.faults.brownout ||
                        pkt.faults.volt_sag || pkt.faults.extreme_humidity ||
                        pkt.faults.low_soc;
    if (hasRealFault) {
        g_oled.print("FLT:");
        if (pkt.faults.batt_removed)     g_oled.print("NOBAT ");
        if (pkt.faults.brownout)         g_oled.print("BR ");
        if (pkt.faults.volt_sag) {
            float vm = (pkt.battery.voltage_min_v > 0.5f) ? pkt.battery.voltage_min_v : pkt.battery.voltage_v;
            g_oled.printf("MIN%.2f ", vm);
        }
        if (pkt.faults.tamper)           g_oled.print("TMP ");
        if (pkt.faults.over_temp)        g_oled.print("OT ");
        if (pkt.faults.extreme_humidity) g_oled.print("RH ");
        if (pkt.faults.low_soc)          g_oled.print("LOW ");
    } else {
        const char* pwr = (pkt.usb_powered && !pkt.soc_policy_on) ? "USB" :
                          (pkt.usb_powered ? "U+S" : "BAT");
        g_oled.printf("Q:%4.0fm %+3.0fd %s %s",
                      pkt.battery.coulomb_mah,
                      pkt.harvesting.elevation_deg,
                      pkt.environment.raining ? "WET" : "DRY",
                      pwr);
    }

    g_oled.display();
}

void OledDisplay::clear() {
    g_oled.clearDisplay();
    g_oled.display();
}

#else  // ENABLE_OLED == 0 — stub implementations

bool OledDisplay::begin()                                       { return false; }
void OledDisplay::showBooting(const char*)                        { }
void OledDisplay::update(const TelemetryPacket&, SleepTier)    { }
void OledDisplay::clear()                                       { }

#endif
