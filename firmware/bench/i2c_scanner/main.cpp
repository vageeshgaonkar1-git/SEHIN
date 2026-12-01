// ============================================================
//  SEHIN — bench/i2c_scanner
//  Stage 0: scan I2C bus, verify all expected addresses respond.
//  Flash with:  pio run -e bench_i2c -t upload
// ============================================================

#include <Arduino.h>
#include <Wire.h>
#include "../../include/pins.h"

void setup() {
    Serial.begin(115200);
    delay(500);
    Serial.println("\n=== SEHIN I2C Scanner ===");

    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    Wire.setClock(100000);

    struct Expected { uint8_t addr; const char* name; bool required; };
    Expected expected[] = {
        { I2C_ADDR_INA3221, "INA3221",  true  },
        { I2C_ADDR_BH1750,  "BH1750",   true  },
        { I2C_ADDR_BME280,  "BME280",   false },
        { I2C_ADDR_OLED,    "SSD1306",  false },
    };

    Serial.println("Scanning 0x01..0x7F …\n");

    int found = 0;
    for (uint8_t addr = 1; addr < 128; addr++) {
        Wire.beginTransmission(addr);
        if (Wire.endTransmission() == 0) {
            Serial.printf("  0x%02X  found", addr);
            for (auto& e : expected) {
                if (e.addr == addr) {
                    Serial.printf("  → %s%s", e.name,
                                  e.required ? " [REQUIRED]" : " [optional]");
                }
            }
            Serial.println();
            found++;
        }
        delay(5);
    }

    Serial.printf("\n%d device(s) found.\n", found);

    // Report any missing required devices
    bool all_ok = true;
    for (auto& e : expected) {
        if (!e.required) continue;
        Wire.beginTransmission(e.addr);
        if (Wire.endTransmission() != 0) {
            Serial.printf("MISSING required device: %s (0x%02X)\n",
                          e.name, e.addr);
            all_ok = false;
        }
    }
    if (all_ok) Serial.println("All required devices present — Stage 0 PASS.");
}

void loop() {
    // Rescan every 5 s so you can hotplug modules during bring-up
    delay(5000);
    Serial.println("\n--- Rescan ---");

    int found = 0;
    for (uint8_t addr = 1; addr < 128; addr++) {
        Wire.beginTransmission(addr);
        if (Wire.endTransmission() == 0) {
            Serial.printf("  0x%02X\n", addr);
            found++;
        }
        delay(5);
    }
    Serial.printf("%d device(s).\n", found);
}
