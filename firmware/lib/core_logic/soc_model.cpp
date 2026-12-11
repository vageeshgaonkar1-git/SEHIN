// ============================================================
//  SEHIN — soc_model.cpp
// ============================================================

#include "soc_model.h"
#include <math.h>

#ifndef UNIT_TEST
  #include "../../include/config.h"
#else
  // Provide defaults when compiling for native test runner
  #define SOC_REST_MA_THRESH   15.0f
  #define SOC_FULL_V           4.15f
  #define SOC_FULL_I_MA        50.0f
  #define BATT_CAPACITY_MAH    2500.0f
  #define I_SLEEP_UA           300.0f
#endif

// ── OCV table (replace with a measured curve from your cell) ─
// { voltage_v, soc_pct }  — sorted descending
static const float OCV_TABLE[][2] = {
    { 4.20f, 100.0f },
    { 3.95f,  75.0f },
    { 3.75f,  50.0f },
    { 3.60f,  25.0f },
    { 3.30f,   0.0f },
};
static const int OCV_ROWS = sizeof(OCV_TABLE) / sizeof(OCV_TABLE[0]);

// ── Helper: clamp ────────────────────────────────────────────
static inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

// ── ocvToSoc ─────────────────────────────────────────────────
float SocModel::ocvToSoc(float v) {
    if (v >= OCV_TABLE[0][0]) return 100.0f;
    if (v <= OCV_TABLE[OCV_ROWS-1][0]) return 0.0f;

    for (int i = 0; i < OCV_ROWS - 1; i++) {
        float v_hi  = OCV_TABLE[i][0],   s_hi = OCV_TABLE[i][1];
        float v_lo  = OCV_TABLE[i+1][0], s_lo = OCV_TABLE[i+1][1];
        if (v <= v_hi && v >= v_lo) {
            float frac = (v - v_lo) / (v_hi - v_lo);
            return s_lo + frac * (s_hi - s_lo);
        }
    }
    return 50.0f; // should not reach here
}

// ── init ─────────────────────────────────────────────────────
void SocModel::init(float voltage_v, float capacity_mah) {
    _capacity_mah = capacity_mah > 0 ? capacity_mah : BATT_CAPACITY_MAH;
    _soc_pct      = ocvToSoc(voltage_v);
    _coulomb_mah  = _soc_pct / 100.0f * _capacity_mah;
    _src          = SocSrc::OCV;
}

// ── restore ──────────────────────────────────────────────────
void SocModel::restore(float soc_pct, float coulomb_mah, SocSrc src, float capacity_mah) {
    _capacity_mah = capacity_mah > 0 ? capacity_mah : BATT_CAPACITY_MAH;
    _soc_pct      = clampf(soc_pct, 0.0f, 100.0f);
    _coulomb_mah  = clampf(coulomb_mah, 0.0f, _capacity_mah);
    _src          = src;
}

// ── computeLoadMw ────────────────────────────────────────────
float SocModel::computeLoadMw(float solar_mw, float wind_mw,
                              float batt_v, float batt_ma) {
    // batt_ma > 0 means charging (energy leaving bus into cell);
    // batt_ma < 0 means discharging (cell supplying energy to bus).
    float load = 0.85f * solar_mw + wind_mw - (batt_ma * batt_v);
    return load > 0.0f ? load : 0.0f;
}

// ── integrateActive ──────────────────────────────────────────
void SocModel::integrateActive(float i_ma, float dt_s) {
    if (dt_s <= 0.0f) return;
    float delta_mah = i_ma * dt_s / 3600.0f;   // positive = charge in
    _coulomb_mah   += delta_mah;
    _coulomb_mah    = clampf(_coulomb_mah, 0.0f, _capacity_mah);
    _soc_pct        = (_coulomb_mah / _capacity_mah) * 100.0f;
    _soc_pct        = clampf(_soc_pct, 0.0f, 100.0f);
    if (_src == SocSrc::OCV) _src = SocSrc::COULOMB;
}

// ── integrateSleep ───────────────────────────────────────────
void SocModel::integrateSleep(float i_chg_prev_ma, float i_chg_now_ma,
                               float i_sleep_ua,    float dt_sleep_s) {
    if (dt_sleep_s <= 0.0f) return;

    // Trapezoidal average of charge current over sleep window
    float i_chg_avg   = (i_chg_prev_ma + i_chg_now_ma) * 0.5f;
    float i_sleep_ma  = i_sleep_ua / 1000.0f;
    float net_i_ma    = i_chg_avg - i_sleep_ma;
    float delta_mah   = net_i_ma * dt_sleep_s / 3600.0f;

    _coulomb_mah  += delta_mah;
    _coulomb_mah   = clampf(_coulomb_mah, 0.0f, _capacity_mah);
    _soc_pct       = (_coulomb_mah / _capacity_mah) * 100.0f;
    _soc_pct       = clampf(_soc_pct, 0.0f, 100.0f);
    if (_src == SocSrc::OCV) _src = SocSrc::COULOMB;
}

// ── fuseOcv ──────────────────────────────────────────────────
void SocModel::fuseOcv(float voltage_v) {
    float soc_ocv = ocvToSoc(voltage_v);

    // Large discrepancy → jump to OCV
    if (fabsf(soc_ocv - _soc_pct) > 20.0f) {
        _soc_pct     = soc_ocv;
        _coulomb_mah = _soc_pct / 100.0f * _capacity_mah;
        _src         = SocSrc::OCV;
        return;
    }

    // Small discrepancy → weighted blend (90 % coulomb, 10 % OCV)
    _soc_pct     = 0.9f * _soc_pct + 0.1f * soc_ocv;
    _soc_pct     = clampf(_soc_pct, 0.0f, 100.0f);
    _coulomb_mah = _soc_pct / 100.0f * _capacity_mah;
    _src         = SocSrc::FUSED;
}

// ── anchorFullCharge ─────────────────────────────────────────
void SocModel::anchorFullCharge() {
    _soc_pct     = 100.0f;
    _coulomb_mah = _capacity_mah;
    _src         = SocSrc::OCV;   // reset as if fresh OCV read
}
