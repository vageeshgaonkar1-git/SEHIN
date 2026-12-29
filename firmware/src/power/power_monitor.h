#pragma once
// ============================================================
//  SEHIN — power_monitor.h
//  INA3221 3-channel reader.
//  Owner: Member 1 — Power & BMS
// ============================================================

#include "../../include/types.h"

class PowerMonitor {
public:
    // Initialise INA3221 on I2C, configure shunt resistors.
    // Returns false if device not found on bus.
    bool begin();

    // Read all 3 channels; compute shares and load.
    // Clamps source channels to ≥ 0 (noise protection).
    PowerSnapshot readAll();

    // Fast single-channel battery sample (Ch3) for sag checks under servo / Wi-Fi load.
    bool readBattQuick(float& v_out, float& ma_out);

    // Put INA3221 into power-down mode before deep sleep.
    void powerDown();

    bool isReady() const { return _ready; }

private:
    bool _ready = false;
    // INA3221 register helpers
    int16_t  readReg(uint8_t reg);
    void     writeReg(uint8_t reg, uint16_t val);

    // Channel voltage from bus-voltage register
    float channelBusV(uint8_t ch);
    // Channel current from shunt register (100 mΩ shunt assumed)
    float channelCurrentMa(uint8_t ch);
};
