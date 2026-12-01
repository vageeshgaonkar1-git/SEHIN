// ============================================================
//  SEHIN — oled_display.cpp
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

void OledDisplay::update(const TelemetryPacket& pkt, SleepTier tier) {
    g_oled.clearDisplay();
    g_oled.setCursor(0, 0);

    // Line 0: title + tier
    g_oled.printf("SEHIN  T%d %s\n",
                  static_cast<int>(tier), tierModeName(tier));

    // Line 1: SOC
    g_oled.printf("SOC: %.1f%%  %s\n",
                  pkt.battery.soc_pct, socSrcName(pkt.battery.soc_src));

    // Line 2: Battery voltage + temp
    g_oled.printf("%.3fV  %.1fC\n",
                  pkt.battery.voltage_v, pkt.battery.temp_c);

    // Line 3: Solar + wind power
    g_oled.printf("Sol:%.0fmW  Wnd:%.0fmW\n",
                  pkt.power.solar.power_mw, pkt.power.wind.power_mw);

    // Line 4: RPM + lux
    g_oled.printf("RPM:%lu  Lux:%.0f\n",
                  (unsigned long)pkt.harvesting.vawt_rpm,
                  pkt.environment.lux);

    // Line 5: Faults
    if (pkt.faults.any()) {
        g_oled.printf("FAULT:");
        if (pkt.faults.over_temp)    g_oled.print("OT ");
        if (pkt.faults.sensor_fault) g_oled.print("SF ");
        if (pkt.faults.brownout)     g_oled.print("BR ");
        if (pkt.faults.cold_charge)  g_oled.print("CC ");
    } else {
        g_oled.printf("Wake:%s  #%lu",
                      pkt.wake_reason,
                      (unsigned long)pkt.boot_count);
    }

    g_oled.display();
}

void OledDisplay::clear() {
    g_oled.clearDisplay();
    g_oled.display();
}

#else  // ENABLE_OLED == 0 — stub implementations

bool OledDisplay::begin()                                       { return false; }
void OledDisplay::update(const TelemetryPacket&, SleepTier)    { }
void OledDisplay::clear()                                       { }

#endif
