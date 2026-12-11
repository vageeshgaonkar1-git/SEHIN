#pragma once
// ============================================================
//  SEHIN — soc_model.h
//  Hardware-independent SOC estimation (OCV + Coulomb + fusion).
//  Compilable on native (PC) for unit testing.
// ============================================================

#include <stdint.h>
#include "../../include/types.h"   // SocSrc

class SocModel {
public:
    // Call once after a cold boot with the resting battery voltage.
    // soc_pct is seeded from the OCV table.
    void init(float voltage_v, float capacity_mah);

    // Restore persisted SOC state from RTC memory after deep-sleep wake.
    void restore(float soc_pct, float coulomb_mah, SocSrc src, float capacity_mah);

    // Compute node load power (mW) from harvest and signed battery current (+ = charging).
    static float computeLoadMw(float solar_mw, float wind_mw,
                               float batt_v, float batt_ma);

    // ── OCV lookup ───────────────────────────────────────────
    // Returns SOC [0-100] from resting open-circuit voltage.
    static float ocvToSoc(float voltage_v);

    // ── Active-window Coulomb counting ───────────────────────
    // Call after each INA3221 read cycle.
    // i_ma: signed battery current (+ charging)
    // dt_s: elapsed time since last call (seconds)
    void integrateActive(float i_ma, float dt_s);

    // ── Sleep-window estimation ──────────────────────────────
    // Call once per wake, before integrateActive.
    // i_chg_prev_ma: estimated charge current at end of previous cycle
    // i_chg_now_ma:  estimated charge current at start of this cycle
    // i_sleep_ua:    board sleep current (µA)
    // dt_sleep_s:    actual elapsed sleep time (from RTC timer)
    void integrateSleep(float i_chg_prev_ma, float i_chg_now_ma,
                        float i_sleep_ua,    float dt_sleep_s);

    // ── OCV fusion ───────────────────────────────────────────
    // Call only when battery is at rest and not charging.
    // |i_batt_ma| must be < SOC_REST_MA_THRESH.
    void fuseOcv(float voltage_v);

    // ── Full-charge anchor ───────────────────────────────────
    // Call when v_batt >= SOC_FULL_V and charge taper < SOC_FULL_I_MA.
    void anchorFullCharge();

    // ── Accessors ────────────────────────────────────────────
    float   getSoc()         const { return _soc_pct; }
    float   getCoulombMah()  const { return _coulomb_mah; }
    SocSrc  getSocSrc()      const { return _src; }

private:
    float   _soc_pct      = 50.0f;
    float   _coulomb_mah  = 0.0f;
    float   _capacity_mah = 2500.0f;
    SocSrc  _src          = SocSrc::OCV;
};
