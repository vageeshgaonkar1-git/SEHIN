// ============================================================
//  SEHIN — power_monitor.cpp
// ============================================================

#include "power_monitor.h"
#include <Arduino.h>
#include <Wire.h>
#include "../../include/pins.h"
#include "../../include/config.h"
#include "../../lib/core_logic/soc_model.h"

// INA3221 register map
#define INA3221_REG_CONFIG      0x00
#define INA3221_REG_SHUNT_CH1   0x01
#define INA3221_REG_BUS_CH1     0x02
#define INA3221_REG_SHUNT_CH2   0x03
#define INA3221_REG_BUS_CH2     0x04
#define INA3221_REG_SHUNT_CH3   0x05
#define INA3221_REG_BUS_CH3     0x06
#define INA3221_REG_MANUF_ID    0xFE
#define INA3221_MANUF_ID        0x5449   // 'TI'

#define INA3221_CONFIG_RESET    0x8000
// 1-shot mode, all channels, 4× averaging, 1.1 ms conv time
#define INA3221_CONFIG_DEFAULT  0x7127

// Shunt: 0.1 Ω — INA3221 shunt LSB = 40 µV → 0.4 mA resolution
#define SHUNT_OHMS              0.100f

bool PowerMonitor::begin() {
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    Wire.setClock(100000);

    // Check manufacturer ID
    uint16_t id = static_cast<uint16_t>(readReg(INA3221_REG_MANUF_ID));
    if (id != INA3221_MANUF_ID) {
        Serial.printf("[INA3221] Not found (manuf ID 0x%04X)\n", id);
        return false;
    }

    // Reset then configure
    writeReg(INA3221_REG_CONFIG, INA3221_CONFIG_RESET);
    delay(5);
    writeReg(INA3221_REG_CONFIG, INA3221_CONFIG_DEFAULT);
    analogSetPinAttenuation(PIN_WIND_RAW, ADC_11db);
    _ready = true;
    Serial.println("[INA3221] Ready");
    return true;
}

int16_t PowerMonitor::readReg(uint8_t reg) {
    Wire.beginTransmission(I2C_ADDR_INA3221);
    Wire.write(reg);
    Wire.endTransmission(false);
    Wire.requestFrom(static_cast<uint8_t>(I2C_ADDR_INA3221),
                     static_cast<uint8_t>(2));
    if (Wire.available() < 2) return 0;
    int16_t val = static_cast<int16_t>((Wire.read() << 8) | Wire.read());
    return val;
}

void PowerMonitor::writeReg(uint8_t reg, uint16_t val) {
    Wire.beginTransmission(I2C_ADDR_INA3221);
    Wire.write(reg);
    Wire.write(static_cast<uint8_t>(val >> 8));
    Wire.write(static_cast<uint8_t>(val & 0xFF));
    Wire.endTransmission();
}

float PowerMonitor::channelBusV(uint8_t ch) {
    // ch: 1, 2, or 3
    uint8_t reg = INA3221_REG_BUS_CH1 + (ch - 1) * 2;
    int16_t raw = readReg(reg);
    // Bits 15:3; LSB = 8 mV
    return static_cast<float>(raw >> 3) * 0.008f;
}

float PowerMonitor::channelCurrentMa(uint8_t ch) {
    uint8_t reg = INA3221_REG_SHUNT_CH1 + (ch - 1) * 2;
    int16_t raw = readReg(reg);
    // Shunt voltage in µV (LSB = 40 µV, bits 15:3)
    float shunt_uv = static_cast<float>(raw >> 3) * 40.0f;
    return shunt_uv / (SHUNT_OHMS * 1000.0f);   // → mA
}

PowerSnapshot PowerMonitor::readAll() {
    PowerSnapshot s;
    if (!_ready) return s;

    // Ch1 — Solar (at CN3791 input)
    s.solar.voltage_v  = channelBusV(1);
    s.solar.current_ma = channelCurrentMa(1);
    if (s.solar.current_ma < 0) s.solar.current_ma = 0;   // clamp noise
    s.solar.power_mw   = s.solar.voltage_v * s.solar.current_ma;

    // Ch2 — Wind (at TP4056 input)
    s.wind.voltage_v   = channelBusV(2);
    s.wind.current_ma  = channelCurrentMa(2);
    if (s.wind.current_ma < 0) s.wind.current_ma = 0;
    s.wind.power_mw    = s.wind.voltage_v * s.wind.current_ma;

    // Ch3 — Battery (signed: + charging, – discharging)
    s.batt.voltage_v   = channelBusV(3);
    s.batt.current_ma  = static_cast<float>(BATT_CURRENT_SIGN) * channelCurrentMa(3);
    s.batt.power_mw    = s.batt.voltage_v * s.batt.current_ma;

    // Raw wind turbine voltage on GPIO 39 (1:2 resistor divider)
    uint32_t raw_mv_sum = 0;
    for (int i = 0; i < 16; i++) {
        raw_mv_sum += analogReadMilliVolts(PIN_WIND_RAW);
    }
    s.wind_raw_v = (raw_mv_sum / 16.0f) * WIND_DIVIDER_RATIO / 1000.0f;

    // Source shares
    float total_mw = s.solar.power_mw + s.wind.power_mw;
    if (total_mw > 0.1f) {
        s.solar_share_pct = 100.0f * s.solar.power_mw / total_mw;
        s.wind_share_pct  = 100.0f - s.solar_share_pct;
    } else {
        s.solar_share_pct = 0.0f;
        s.wind_share_pct  = 0.0f;
    }

    // Ch2 reference current cross-check
    #if !WIND_CHARGES_BATTERY
    if (s.wind.voltage_v > 0.05f && WIND_LOAD_OHMS > 1.0f) {
        float expected_ma = (s.wind.voltage_v * 1000.0f) / WIND_LOAD_OHMS;
        Serial.printf("[WIND] Ch2=%.2fV %.1fmA (calc %.1fmA @ %.1f Ohm) raw=%.2fV\n",
                      s.wind.voltage_v, s.wind.current_ma, expected_ma,
                      (float)WIND_LOAD_OHMS, s.wind_raw_v);
    }
    #endif

    // Load estimate
    float wind_for_load_mw = WIND_CHARGES_BATTERY ? s.wind.power_mw : 0.0f;
    s.load_mw = SocModel::computeLoadMw(s.solar.power_mw, wind_for_load_mw,
                                        s.batt.voltage_v, s.batt.current_ma);

    return s;
}

bool PowerMonitor::readBattQuick(float& v_out, float& ma_out) {
    if (!_ready) return false;
    v_out  = channelBusV(3);
    ma_out = static_cast<float>(BATT_CURRENT_SIGN) * channelCurrentMa(3);
    return true;
}

void PowerMonitor::powerDown() {
    if (!_ready) return;
    // Write power-down config (all conv off)
    writeReg(INA3221_REG_CONFIG, 0x0000);
}
