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
    // Match standard blocking conversion mode for maximum compatibility (incl. clone/parasite probes)
    ds_sensors.setWaitForConversion(true);
    int count = ds_sensors.getDeviceCount();
    if (count == 0) {
        delay(20);
        ds_sensors.begin();
        count = ds_sensors.getDeviceCount();
    }
    _ready = (count > 0);
    if (_ready) {
        Serial.printf("[BMS] DS18B20 found (%d device)\n", count);
    } else {
        Serial.println("[BMS] DS18B20 scan returned 0 at boot (will still probe conversion)");
    }
    return _ready;
}

void BmsGuard::startTempConversion() {
    if (!_ready) {
        ds_sensors.begin();
        _ready = (ds_sensors.getDeviceCount() > 0);
    }
    ds_sensors.requestTemperatures();
}

float BmsGuard::readTemp() {
    float t = ds_sensors.getTempCByIndex(0);
    if ((t == DEVICE_DISCONNECTED_C || t == 85.0f) && ds_sensors.getDeviceCount() > 0) {
        // Fallback single retry when device is present on bus
        ds_sensors.requestTemperatures();
        t = ds_sensors.getTempCByIndex(0);
    }
    if (t <= -100.0f || t == 85.0f) {
        Serial.printf("[BMS] DS18B20 error value: %.1f\n", t);
        _ready = false;
        return -127.0f;
    }
    _ready = true;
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
