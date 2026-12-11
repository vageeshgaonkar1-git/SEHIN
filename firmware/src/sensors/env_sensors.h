#pragma once
// ============================================================
//  SEHIN — env_sensors.h
//  BH1750 lux, Raindrop (GPIO-powered), optional BME280.
//  Owner: Member 2 — Harvesting, Sensors & Actuators
// ============================================================

#include "../../include/types.h"

class EnvSensors {
public:
    bool begin();

    // Restore rain debounce state from RTC memory after deep-sleep wake.
    void restore(bool rain_prev, uint8_t dry_count) {
        _rain_prev = rain_prev;
        _dry_count = dry_count;
    }
    bool    rainPrev() const { return _rain_prev; }
    uint8_t dryCount() const { return _dry_count; }

    // Read all enabled sensors, fill env snapshot.
    void read(EnvSnapshot& env);

    // Put sensors into power-down before deep sleep.
    void powerDown();

private:
    bool _bh1750_ok  = false;
    bool _bme280_ok  = false;
    bool _rain_prev  = false;
    uint8_t _dry_count = 0;
};
