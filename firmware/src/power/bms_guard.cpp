// ============================================================
//  SEHIN — bms_guard.cpp
// ============================================================

#include "bms_guard.h"
#include <OneWire.h>
#include <DallasTemperature.h>
#include "../../include/pins.h"
#include "../../include/config.h"

static OneWire           ds_bus(PIN_DS18B20);
static DallasTemperature ds_sensors(&ds_bus);

bool BmsGuard::begin() {
    ds_sensors.begin();
    ds_sensors.setWaitForConversion(false);   // async mode
    int count = ds_sensors.getDeviceCount();
    if (count == 0) {
        delay(15);
        ds_sensors.begin();
        count = ds_sensors.getDeviceCount();
    }
    if (count == 0) {
        Serial.println("[BMS] DS18B20 not found on bus");
        _ready = false;
        return false;
    }
    Serial.printf("[BMS] DS18B20 found (%d device)\n", count);
    _ready = true;
    return true;
}

void BmsGuard::startTempConversion() {
    if (_ready) ds_sensors.requestTemperatures();
}

float BmsGuard::readTemp() {
    if (!_ready) return -127.0f;
    float t = ds_sensors.getTempCByIndex(0);
    // Validate DS18B20 error values
    if (t == -127.0f || t == 85.0f) {
        Serial.printf("[BMS] DS18B20 error value: %.1f\n", t);
        return -127.0f;
    }
    return t;
}

void BmsGuard::evaluate(const PowerSnapshot& snap, float temp_c,
                         FaultFlags& faults) {
    // ── Battery removed / open holder ────────────────────────
    if (snap.batt.voltage_v < BATT_REMOVED_V) {
        faults.batt_removed = true;
        Serial.printf("[BMS] BATT_REMOVED: Vbatt %.3f V < %.2f V\n",
                      snap.batt.voltage_v, (float)BATT_REMOVED_V);
    }

    // ── Sensor fault ─────────────────────────────────────────
    if (temp_c <= -126.0f || temp_c == 85.0f) {
        faults.sensor_fault = true;
        Serial.println("[BMS] SENSOR_FAULT: DS18B20 invalid reading");
    }

    // ── Over-temperature ─────────────────────────────────────
    if (!_over_temp && temp_c > BATT_TEMP_MAX_C && temp_c < 84.0f) {
        _over_temp          = true;
        faults.over_temp    = true;
        Serial.printf("[BMS] OVER_TEMP: %.1f °C > %.1f\n",
                      temp_c, (float)BATT_TEMP_MAX_C);
    } else if (_over_temp && temp_c < BATT_TEMP_CLEAR_C) {
        _over_temp          = false;
        faults.over_temp    = false;
        Serial.println("[BMS] Over-temp cleared");
    } else if (_over_temp) {
        faults.over_temp = true;   // latch until cleared
    }

    // ── Cold-charge warning ───────────────────────────────────
    if (temp_c < BATT_TEMP_MIN_CHARGE_C && temp_c > -50.0f) {
        faults.cold_charge = true;
        Serial.printf("[BMS] COLD_CHARGE: %.1f °C\n", temp_c);
    }

    // ── Hibernate guard ───────────────────────────────────────
    // Only evaluate when battery is at rest (small current)
    bool at_rest = fabsf(snap.batt.current_ma) < SOC_REST_MA_THRESH;
    if (at_rest) {
        if (!_hibernating && snap.batt.voltage_v < BATT_CUTOFF_V) {
            _hibernating = true;
            Serial.printf("[BMS] HIBERNATE: Vbatt %.3f V < %.3f V\n",
                          snap.batt.voltage_v, (float)BATT_CUTOFF_V);
        } else if (_hibernating && snap.batt.voltage_v >= BATT_RESUME_V) {
            _hibernating = false;
            Serial.println("[BMS] Hibernate cleared: voltage recovered");
        }
    }
}
