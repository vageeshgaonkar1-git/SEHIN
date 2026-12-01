// ============================================================
//  SEHIN — env_sensors.cpp
// ============================================================

#include "env_sensors.h"
#include <Arduino.h>
#include <Wire.h>
#include <BH1750.h>
#include "../../include/pins.h"
#include "../../include/config.h"

#if ENABLE_BME280
#include <Adafruit_BME280.h>
static Adafruit_BME280 g_bme;
#endif

static BH1750 g_bh1750(I2C_ADDR_BH1750);

bool EnvSensors::begin() {
    // BH1750
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    Wire.setClock(100000);
    if (g_bh1750.begin(BH1750::CONTINUOUS_HIGH_RES_MODE)) {
        _bh1750_ok = true;
        Serial.println("[ENV] BH1750 ready");
    } else {
        Serial.println("[ENV] BH1750 not found");
    }

    // Raindrop power pin
    pinMode(PIN_RAIN_PWR, OUTPUT);
    pinMode(PIN_RAIN_DO,  INPUT);

    #if ENABLE_BME280
    if (g_bme.begin(I2C_ADDR_BME280, &Wire)) {
        _bme280_ok = true;
        g_bme.setSampling(Adafruit_BME280::MODE_FORCED,
                          Adafruit_BME280::SAMPLING_X2,
                          Adafruit_BME280::SAMPLING_X2,
                          Adafruit_BME280::SAMPLING_X2,
                          Adafruit_BME280::FILTER_X2);
        Serial.println("[ENV] BME280 ready");
    } else {
        Serial.println("[ENV] BME280 not found");
    }
    #endif

    return _bh1750_ok;
}

void EnvSensors::read(EnvSnapshot& env) {
    // ── Lux (BH1750) ─────────────────────────────────────────
    if (_bh1750_ok) {
        env.lux = g_bh1750.readLightLevel();
    } else {
        env.lux = 0.0f;
    }

    // ── Raindrop (GPIO-powered, active-LOW when wet) ──────────
    // RAIN_PWR is already HIGH from main.cpp
    bool wet_reading = (digitalRead(PIN_RAIN_DO) == LOW);

    if (wet_reading) {
        env.raining = true;
        _dry_count  = 0;
    } else {
        // Clear rain only after RAIN_CLEAR_CYCLES consecutive dry reads
        if (_rain_prev) {
            _dry_count++;
            if (_dry_count >= RAIN_CLEAR_CYCLES) {
                env.raining = false;
                _dry_count  = 0;
            } else {
                env.raining = true;   // still counting dry cycles
            }
        } else {
            env.raining = false;
        }
    }
    _rain_prev = env.raining;

    // ── BME280 (optional) ────────────────────────────────────
    #if ENABLE_BME280
    if (_bme280_ok) {
        g_bme.takeForcedMeasurement();
        env.temp_c      = g_bme.readTemperature();
        env.humidity_pct= g_bme.readHumidity();
        env.pressure_hpa= g_bme.readPressure() / 100.0f;
    }
    #endif

    Serial.printf("[ENV] lux=%.1f rain=%d\n", env.lux, (int)env.raining);
}

void EnvSensors::powerDown() {
    if (_bh1750_ok) {
        Wire.beginTransmission(I2C_ADDR_BH1750);
        Wire.write(0x00);  // power-down
        Wire.endTransmission();
    }
    // BME280 goes to sleep automatically in forced mode
}
