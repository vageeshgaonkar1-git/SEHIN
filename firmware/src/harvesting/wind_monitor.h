#pragma once
// ============================================================
//  SEHIN — wind_monitor.h
//  A3144 Hall sensor ISR + 1-second RPM window.
//  Owner: Member 2 — Harvesting, Sensors & Actuators
// ============================================================

#include "../../include/types.h"

class WindMonitor {
public:
    // Attach the FALLING-edge ISR to PIN_HALL_DO.
    void beginWindow();

    // Returns true when 1000 ms window has elapsed.
    bool windowComplete() const;

    // Freeze pulse count, compute RPM, fill HarvestSnapshot.rpm.
    void endWindow(HarvestSnapshot& snap);

private:
    uint32_t _window_start_ms = 0;
};
