#pragma once
// ============================================================
//  SEHIN — tier_policy.h
//  SOC → SleepTier mapping with hysteresis + interval lookup.
// ============================================================

#include <stdint.h>
#include "../../include/types.h"

class TierPolicy {
public:
    TierPolicy() = default;

    // Restore persisted tier from RTC memory after deep-sleep wake.
    void restore(SleepTier tier) { _tier = tier; }

    // ── Evaluate tier ────────────────────────────────────────
    // Call once per wake cycle after SOC update.
    // is_hibernating: true when V_batt < BATT_CUTOFF_V
    // is_night:       true when night mode is active
    // Returns updated tier (also stored internally).
    SleepTier evaluate(float soc_pct, bool is_hibernating, bool is_night);

    // ── Wake interval ────────────────────────────────────────
    // Returns the sleep interval in seconds for the current tier/mode.
    uint32_t intervalSeconds(bool demo_mode, bool is_night = false) const;

    // ── Accessors ────────────────────────────────────────────
    SleepTier currentTier() const { return _tier; }

private:
    SleepTier _tier = SleepTier::NORMAL;
};
