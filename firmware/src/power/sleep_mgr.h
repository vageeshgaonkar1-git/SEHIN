#pragma once
// ============================================================
//  SEHIN — sleep_mgr.h
//  Deep-sleep arming: GPIO hold, servo-rail off, sensor power.
//  Owner: Member 1 — Power & BMS
// ============================================================

#include <stdint.h>

class SleepMgr {
public:
    // Arms timer (and optionally EXT0) then enters deep sleep.
    // interval_s:   timer wake interval in seconds
    // use_ext0:     true to arm EXT0 wake on PIN_RAIN_DO
    // ext0_pin:     GPIO number for EXT0 (must be RTC-capable)
    // is_night:     if true, keep RTC peripheral power domain
    [[noreturn]]
    void armAndSleep(uint32_t interval_s, bool use_ext0,
                     uint8_t ext0_pin, bool is_night);
};
