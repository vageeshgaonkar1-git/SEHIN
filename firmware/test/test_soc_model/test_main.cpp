// ============================================================
//  SEHIN — test/test_soc_model
//  Unity tests for SocModel (native env, no hardware needed).
//  Run with:  pio test -e native
// ============================================================

#include <unity.h>
#include "../../lib/core_logic/soc_model.h"

static SocModel soc;

void setUp()    { }
void tearDown() { }

// ── OCV table endpoints ──────────────────────────────────────
void test_ocv_full() {
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 100.0f, SocModel::ocvToSoc(4.20f));
}

void test_ocv_empty() {
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 0.0f, SocModel::ocvToSoc(3.30f));
}

void test_ocv_clamp_above() {
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 100.0f, SocModel::ocvToSoc(4.50f));
}

void test_ocv_clamp_below() {
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 0.0f, SocModel::ocvToSoc(2.80f));
}

void test_ocv_midpoint() {
    // 3.75 V → 50 % from table
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 50.0f, SocModel::ocvToSoc(3.75f));
}

// ── Init seeds from OCV ──────────────────────────────────────
void test_init_seeds_ocv() {
    soc.init(3.75f, 2500.0f);
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 50.0f, soc.getSoc());
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(SocSrc::OCV),
                      static_cast<uint8_t>(soc.getSocSrc()));
}

// ── Active integration ───────────────────────────────────────
void test_integrate_charge() {
    soc.init(3.75f, 2500.0f);   // SOC ≈ 50 %
    float before = soc.getSoc();
    // Charge at 500 mA for 1 hour → +20 % on 2500 mAh
    soc.integrateActive(500.0f, 3600.0f);
    TEST_ASSERT_GREATER_THAN(before, soc.getSoc());
}

void test_integrate_discharge() {
    soc.init(3.95f, 2500.0f);   // SOC ≈ 75 %
    float before = soc.getSoc();
    // Discharge at 200 mA for 10 min
    soc.integrateActive(-200.0f, 600.0f);
    TEST_ASSERT_LESS_THAN(before, soc.getSoc());
}

void test_soc_clamps_zero() {
    soc.init(3.30f, 100.0f);    // SOC ≈ 0 %, capacity 100 mAh
    soc.integrateActive(-500.0f, 3600.0f);  // overdischarge
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 0.0f, soc.getSoc());
}

void test_soc_clamps_hundred() {
    soc.init(4.20f, 100.0f);
    soc.integrateActive(500.0f, 3600.0f);   // over-charge
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 100.0f, soc.getSoc());
}

// ── Full-charge anchor ───────────────────────────────────────
void test_anchor_full_charge() {
    soc.init(3.75f, 2500.0f);
    soc.integrateActive(-100.0f, 600.0f);   // discharge a bit
    soc.anchorFullCharge();
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 100.0f, soc.getSoc());
}

// ── OCV fusion — large discrepancy jumps ─────────────────────
void test_fusion_large_discrepancy() {
    soc.init(3.60f, 2500.0f);    // OCV → ~25 %
    // Drift coulomb counter to 80 % artificially
    soc.integrateActive(1375.0f, 3600.0f);  // +55 % on 2500 mAh
    // Fuse with actual OCV 3.60 V → should jump toward 25 %
    soc.fuseOcv(3.60f);
    TEST_ASSERT_LESS_THAN(70.0f, soc.getSoc());   // jumped down significantly
}

// ── Sleep integration ────────────────────────────────────────
void test_sleep_integration_net_zero() {
    soc.init(3.75f, 2500.0f);
    float before = soc.getSoc();
    // 50 mA charge in, 50 mA charge equivalent out → net ~zero
    soc.integrateSleep(50.0f, 50.0f, 50000.0f, 300.0f);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, before, soc.getSoc());
}

void test_restore_preserves_state() {
    soc.restore(68.5f, 1712.5f, SocSrc::FUSED, 2500.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 68.5f, soc.getSoc());
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 1712.5f, soc.getCoulombMah());
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(SocSrc::FUSED),
                      static_cast<uint8_t>(soc.getSocSrc()));
}

void test_compute_load_mw_charging_and_discharging() {
    // Charging: 200 mW solar * 0.85 + 30 mW wind = 200 mW; 3.8 V * 40 mA = 152 mW -> 48 mW load
    float load_chg = SocModel::computeLoadMw(200.0f, 30.0f, 3.8f, 40.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 48.0f, load_chg);

    // Discharging: 0 harvest, 3.6 V * -25 mA -> +90 mW load
    float load_dis = SocModel::computeLoadMw(0.0f, 0.0f, 3.6f, -25.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 90.0f, load_dis);
}

// ── Entry point ─────────────────────────────────────────────
int main(int argc, char** argv) {
    UNITY_BEGIN();
    RUN_TEST(test_ocv_full);
    RUN_TEST(test_ocv_empty);
    RUN_TEST(test_ocv_clamp_above);
    RUN_TEST(test_ocv_clamp_below);
    RUN_TEST(test_ocv_midpoint);
    RUN_TEST(test_init_seeds_ocv);
    RUN_TEST(test_integrate_charge);
    RUN_TEST(test_integrate_discharge);
    RUN_TEST(test_soc_clamps_zero);
    RUN_TEST(test_soc_clamps_hundred);
    RUN_TEST(test_anchor_full_charge);
    RUN_TEST(test_fusion_large_discrepancy);
    RUN_TEST(test_sleep_integration_net_zero);
    RUN_TEST(test_restore_preserves_state);
    RUN_TEST(test_compute_load_mw_charging_and_discharging);
    return UNITY_END();
}
