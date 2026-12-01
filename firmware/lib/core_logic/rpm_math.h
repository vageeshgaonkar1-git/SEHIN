#pragma once
// ============================================================
//  SEHIN — rpm_math.h
//  Pulse count → RPM conversion.
//  Header-only; no .cpp needed.
// ============================================================

#include <stdint.h>

#ifndef UNIT_TEST
  #include "../../include/config.h"
#else
  #define MAGNETS_PER_REV  1
#endif

// Compute RPM from pulse count in a 1-second window.
// window_ms: actual measurement window length (nominally 1000)
inline uint32_t pulsesToRpm(uint32_t pulses, uint32_t window_ms,
                             uint8_t magnets_per_rev = MAGNETS_PER_REV) {
    if (window_ms == 0 || magnets_per_rev == 0) return 0;
    // RPM = (pulses / magnets_per_rev) * (60000 / window_ms)
    return static_cast<uint32_t>(
        (static_cast<float>(pulses) / magnets_per_rev)
        * (60000.0f / window_ms)
    );
}
