// ============================================================
//  SEHIN — bench/hall_rpm
//  Stage 1: A3144 Hall sensor pulse count vs reference.
//  Flash with:  pio run -e bench_hall -t upload
// ============================================================

#include <Arduino.h>
#include "../../include/pins.h"
#include "../../include/config.h"
#include "../../lib/core_logic/rpm_math.h"

static volatile uint32_t s_pulses = 0;
static volatile uint32_t s_last_us = 0;

void IRAM_ATTR onHall() {
    uint32_t now = micros();
    if (now - s_last_us > 2000) {   // 2 ms debounce
        s_pulses++;
        s_last_us = now;
    }
}

void setup() {
    Serial.begin(115200);
    delay(500);
    Serial.println("=== SEHIN Hall RPM bench ===");
    Serial.printf("Magnets/rev=%d\n", MAGNETS_PER_REV);

    #if PIN_HALL_PWR >= 0
    pinMode(PIN_HALL_PWR, OUTPUT);
    digitalWrite(PIN_HALL_PWR, HIGH);
    #endif
    delay(SENSOR_SETTLE_MS);

    pinMode(PIN_HALL_DO, INPUT);
    attachInterrupt(digitalPinToInterrupt(PIN_HALL_DO), onHall, FALLING);

    Serial.println("Spinning every 1 s:");
}

void loop() {
    // Freeze for 1 s measurement window
    uint32_t t0 = millis();
    s_pulses = 0;
    while (millis() - t0 < 1000) yield();

    uint32_t p;
    portDISABLE_INTERRUPTS();
    p = s_pulses;
    portENABLE_INTERRUPTS();

    uint32_t rpm = pulsesToRpm(p, 1000, MAGNETS_PER_REV);
    Serial.printf("Pulses=%lu  RPM=%lu\n", (unsigned long)p, (unsigned long)rpm);
}
