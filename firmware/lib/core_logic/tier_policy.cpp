// ============================================================
//  SEHIN — tier_policy.cpp
// ============================================================

#include "tier_policy.h"

#ifndef UNIT_TEST
  #include "../../include/config.h"
#else
  #define TIER_HYST_PCT        3.0f
  #define TIER1_SOC_MIN        80.0f
  #define TIER2_SOC_MIN        50.0f
  #define TIER3_SOC_MIN        30.0f
  #define TIER4_SOC_MIN        15.0f
  #define TIER1_INTERVAL_S     60
  #define TIER2_INTERVAL_S     300
  #define TIER3_INTERVAL_S     900
  #define TIER4_INTERVAL_S     1800
  #define TIER5_INTERVAL_S     3600
  #define NIGHT_INTERVAL_S     300
  #define HIBERNATE_INTERVAL_S 21600
  #define TIER1_DEMO_S         10
  #define TIER2_DEMO_S         15
  #define TIER3_DEMO_S         20
  #define TIER4_DEMO_S         30
  #define TIER5_DEMO_S         45
#endif

// ── Tier boundaries with hysteresis ─────────────────────────
// Tier drops instantly when SOC falls below boundary.
// Tier rises only when SOC >= boundary + TIER_HYST_PCT.
SleepTier TierPolicy::evaluate(float soc, bool hibernating, bool night) {
    if (hibernating) {
        _tier = SleepTier::HIBERNATE;
        return _tier;
    }

    SleepTier desired;

    if      (soc >= TIER1_SOC_MIN) desired = SleepTier::FULL;
    else if (soc >= TIER2_SOC_MIN) desired = SleepTier::NORMAL;
    else if (soc >= TIER3_SOC_MIN) desired = SleepTier::ECO;
    else if (soc >= TIER4_SOC_MIN) desired = SleepTier::LOW_POWER;
    else                           desired = SleepTier::CRITICAL;

    // Convert enum to integer for comparison
    uint8_t cur = static_cast<uint8_t>(_tier);
    uint8_t des = static_cast<uint8_t>(desired);

    if (des > cur) {
        // Moving to a lower (worse) tier — apply immediately
        _tier = desired;
    } else if (des < cur) {
        // Moving to a higher (better) tier — apply hysteresis
        // Find boundary that separates desired from current tier
        float boundary = 0.0f;
        switch (desired) {
            case SleepTier::FULL:      boundary = TIER1_SOC_MIN; break;
            case SleepTier::NORMAL:    boundary = TIER2_SOC_MIN; break;
            case SleepTier::ECO:       boundary = TIER3_SOC_MIN; break;
            case SleepTier::LOW_POWER: boundary = TIER4_SOC_MIN; break;
            default:                   boundary = 0.0f; break;
        }
        if (soc >= boundary + TIER_HYST_PCT) {
            _tier = desired;
        }
    }
    // else: same tier — no change

    // Night stretches the interval but doesn't change the tier enum
    (void)night;  // used by intervalSeconds() caller

    return _tier;
}

// ── intervalSeconds ─────────────────────────────────────────
uint32_t TierPolicy::intervalSeconds(bool demo, bool is_night) const {
    if (_tier == SleepTier::HIBERNATE) return HIBERNATE_INTERVAL_S;

    if (demo) {
        switch (_tier) {
            case SleepTier::FULL:      return TIER1_DEMO_S;
            case SleepTier::NORMAL:    return TIER2_DEMO_S;
            case SleepTier::ECO:       return TIER3_DEMO_S;
            case SleepTier::LOW_POWER: return TIER4_DEMO_S;
            case SleepTier::CRITICAL:  return TIER5_DEMO_S;
            default:                   return TIER2_DEMO_S;
        }
    }

    uint32_t base;
    switch (_tier) {
        case SleepTier::FULL:      base = TIER1_INTERVAL_S; break;
        case SleepTier::NORMAL:    base = TIER2_INTERVAL_S; break;
        case SleepTier::ECO:       base = TIER3_INTERVAL_S; break;
        case SleepTier::LOW_POWER: base = TIER4_INTERVAL_S; break;
        case SleepTier::CRITICAL:  base = TIER5_INTERVAL_S; break;
        default:                   base = TIER2_INTERVAL_S; break;
    }

    if (is_night) {
        uint32_t stretched = base * 5U;
        if (stretched > 1800U) stretched = 1800U;
        return (stretched > base) ? stretched : base;
    }
    return base;
}
