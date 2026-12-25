// ============================================================
//  SEHIN — env_sensors.cpp
// ============================================================

#include "env_sensors.h"
#include <Arduino.h>
#include <Wire.h>
#include <BH1750.h>
#include "../../include/pins.h"
#include "../../include/config.h"

#if ENABLE_DHT22
#include <DHT.h>
static DHT g_dht(PIN_DHT22, DHT22);
#endif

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

    // Raindrop sensor (GPIO 17 DO; powered directly from 3V3 if PIN_RAIN_PWR < 0)
    #if PIN_RAIN_PWR >= 0
    pinMode(PIN_RAIN_PWR, OUTPUT);
    #endif
    pinMode(PIN_RAIN_DO, INPUT);

    #if ENABLE_DHT22
    g_dht.begin();
    _dht_ok = true;
    _dht_init_ms = millis();
    Serial.printf("[ENV] DHT22 ready on GPIO %d\n", PIN_DHT22);
    #endif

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

    // ── Raindrop (active-LOW when wet) ───────────────────────
    bool wet_reading = (digitalRead(PIN_RAIN_DO) == LOW);

    if (wet_reading) {
        env.raining = true;
        _dry_count  = 0;
    } else {
        if (_rain_prev) {
            _dry_count++;
            if (_dry_count >= RAIN_CLEAR_CYCLES) {
                env.raining = false;
                _dry_count  = 0;
            } else {
                env.raining = true;
            }
        } else {
            env.raining = false;
        }
    }
    _rain_prev = env.raining;

    // ── DHT22 (GPIO 16) with 2 s warm-up & cached fallback ───
    #if ENABLE_DHT22
    if (_dht_ok) {
        // Ensure >= 2000 ms stabilization after begin() before sampling DHT22
        uint32_t elapsed = millis() - _dht_init_ms;
        if (!_has_dht_valid && elapsed < 2050UL) {
            delay(2050UL - elapsed);
        }
        float t = g_dht.readTemperature();
        float h = g_dht.readHumidity();
        if (isnan(t) || isnan(h)) {
            delay(250);
            t = g_dht.readTemperature();
            h = g_dht.readHumidity();
        }
        if (!isnan(t) && t > -40.0f && t < 80.0f &&
            !isnan(h) && h >= 0.0f && h <= 100.0f) {
            _last_temp_c   = t;
            _last_hum_pct  = h;
            _has_dht_valid = true;
        }
        if (_has_dht_valid) {
            env.temp_c       = _last_temp_c;
            env.humidity_pct = _last_hum_pct;
        }
    }
    #endif

    // ── BME280 (optional) ────────────────────────────────────
    #if ENABLE_BME280
    if (_bme280_ok) {
        g_bme.takeForcedMeasurement();
        env.temp_c       = g_bme.readTemperature();
        env.humidity_pct = g_bme.readHumidity();
        env.pressure_hpa = g_bme.readPressure() / 100.0f;
    }
    #endif

    Serial.printf("[ENV] lux=%.1f rain=%d T=%.1fC RH=%.1f%%\n",
                  env.lux, (int)env.raining, env.temp_c, env.humidity_pct);
}

void EnvSensors::powerDown() {
    if (_bh1750_ok) {
        Wire.beginTransmission(I2C_ADDR_BH1750);
        Wire.write(0x00);
        Wire.endTransmission();
    }
}
