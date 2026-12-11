#pragma once
// ============================================================
//  SEHIN — solar_tracker.h
//  Dual-axis LDR solar tracker.
//  Owner: Member 2 — Harvesting, Sensors & Actuators
// ============================================================

#include "../../include/types.h"

class SolarTracker {
public:
    // Restore dusk-home flag from RTC memory after deep-sleep wake.
    void restore(bool home_done_tonight) { _home_done_tonight = home_done_tonight; }
    bool homeDoneTonight() const { return _home_done_tonight; }

    // Move to the rain/storm park pose immediately.
    void park();

    // Move to the dusk-home east-facing pose (once per night).
    void goHome();

    // Main update: evaluate LDRs, decide if move is needed,
    // actuate servos if gating conditions are met.
    // az_deg / el_deg are updated in-place and stored to RTC by caller.
    void update(const EnvSnapshot& env, const PowerSnapshot& power,
                SleepTier tier, float& az_deg, float& el_deg,
                bool can_move, uint32_t vawt_rpm = 0);

private:
    // Read all four LDRs (8-sample average each).
    // Returns raw (corrected) ADC counts.
    void readLdrs(int& north, int& south, int& east, int& west);

    // Move one servo to target_deg (clamped to limits).
    // Returns actual new position.
    float moveServo(uint8_t pin, float current_deg, float target_deg,
                    float min_deg, float max_deg);

    // Activate and deactivate the high-side servo-rail switch.
    void railOn();
    void railOff();

    bool _home_done_tonight = false;  // tracks dusk-home for this night
};
