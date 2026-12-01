// ============================================================
//  SEHIN — wind_monitor.cpp
// ============================================================

#include "wind_monitor.h"
#include <Arduino.h>
#include "../../include/pins.h"
#include "../../include/config.h"
#include "../../lib/core_logic/rpm_math.h"

// ── ISR globals ──────────────────────────────────────────────
static volatile uint32_t s_pulse_count = 0;
static volatile uint32_t s_last_pulse_us = 0;
static const uint32_t DEBOUNCE_US = 2000;  // 2 ms → rejects > 30 000 RPM

static void IRAM_ATTR onHallPulse() {
    uint32_t now = micros();
    if (now - s_last_pulse_us > DEBOUNCE_US) {
        s_pulse_count++;
        s_last_pulse_us = now;
    }
}

void WindMonitor::beginWindow() {
    s_pulse_count      = 0;
    s_last_pulse_us    = 0;
    _window_start_ms   = millis();

    pinMode(PIN_HALL_DO, INPUT);
    attachInterrupt(digitalPinToInterrupt(PIN_HALL_DO), onHallPulse, FALLING);
}

bool WindMonitor::windowComplete() const {
    return (millis() - _window_start_ms) >= 1000;
}

void WindMonitor::endWindow(HarvestSnapshot& snap) {
    detachInterrupt(digitalPinToInterrupt(PIN_HALL_DO));

    // Freeze pulse count atomically
    uint32_t pulses;
    portDISABLE_INTERRUPTS();
    pulses = s_pulse_count;
    portENABLE_INTERRUPTS();

    uint32_t window_ms = millis() - _window_start_ms;
    snap.vawt_rpm = pulsesToRpm(pulses, window_ms, MAGNETS_PER_REV);

    Serial.printf("[WIND] pulses=%lu  RPM=%lu  window=%lu ms\n",
                  (unsigned long)pulses,
                  (unsigned long)snap.vawt_rpm,
                  (unsigned long)window_ms);
}
