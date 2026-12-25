#pragma once
// ============================================================
//  SEHIN — env_sensors.h
//  BH1750 lux, Raindrop (GPIO 17), DHT22 (GPIO 16), optional BME280.
// ============================================================

#include "../../include/types.h"

class EnvSensors {
public:
    bool begin();

    // Restore rain & cached DHT22 state from RTC memory after deep-sleep wake.
    void restore(bool rain_prev, uint8_t dry_count) {
        _rain_prev = rain_prev;
        _dry_count = dry_count;
    }
    void restoreDht(bool has_valid, float last_t, float last_h) {
        _has_dht_valid = has_valid;
        _last_temp_c   = last_t;
        _last_hum_pct  = last_h;
    }
    bool    rainPrev()    const { return _rain_prev; }
    uint8_t dryCount()    const { return _dry_count; }
    bool    hasValidDht() const { return _has_dht_valid; }
    float   lastTempC()   const { return _last_temp_c; }
    float   lastHumPct()  const { return _last_hum_pct; }
    bool    bh1750Ok()    const { return _bh1750_ok; }

    // Read all enabled sensors, fill env snapshot.
    void read(EnvSnapshot& env);

    // Put sensors into power-down before deep sleep.
    void powerDown();

private:
    bool     _bh1750_ok     = false;
    bool     _bme280_ok     = false;
    bool     _dht_ok        = false;
    bool     _has_dht_valid = false;
    bool     _rain_prev     = false;
    uint8_t  _dry_count     = 0;
    uint32_t _dht_init_ms   = 0;
    float    _last_temp_c   = 25.0f;
    float    _last_hum_pct  = 0.0f;
};
