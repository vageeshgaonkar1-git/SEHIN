#pragma once
// ============================================================
//  SEHIN — bms_guard.h
//  DS18B20 temperature, thermal fault logic, hibernate guard.
//  Owner: Member 1 — Power & BMS
// ============================================================

#include "../../include/types.h"

class BmsGuard {
public:
    bool begin();

    // Start DS18B20 async conversion (call once, then wait ~750 ms)
    void startTempConversion();

    // Read completed conversion result.
    // Returns –127 or 85 (DS18B20 error values) on failure.
    float readTemp();

    // Evaluate faults given the full power snapshot and temperature.
    // Updates faults in-place and drives load-rail off if needed.
    void evaluate(const PowerSnapshot& snap, float temp_c, FaultFlags& faults);

    // Restore latched fault states from RTC memory after deep-sleep wake.
    void restore(bool over_temp, bool hibernating) {
        _over_temp   = over_temp;
        _hibernating = hibernating;
    }

    // Returns true when fault is active (over-temp or cutoff)
    bool isHibernating() const { return _hibernating; }
    bool isOverTemp()    const { return _over_temp; }

private:
    bool  _ready       = false;
    bool  _over_temp   = false;
    bool  _hibernating = false;
};
