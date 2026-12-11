// ============================================================
//  SEHIN — test/test_tier_policy
// ============================================================

#include <unity.h>
#include "../../lib/core_logic/tier_policy.h"

static TierPolicy tp;

void setUp()    { }
void tearDown() { }

void test_tier1_at_high_soc() {
    tp.evaluate(85.0f, false, false);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(SleepTier::FULL),
                      static_cast<uint8_t>(tp.currentTier()));
}

void test_tier5_at_low_soc() {
    tp.evaluate(10.0f, false, false);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(SleepTier::CRITICAL),
                      static_cast<uint8_t>(tp.currentTier()));
}

void test_hibernate_overrides_all() {
    tp.evaluate(99.0f, true, false);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(SleepTier::HIBERNATE),
                      static_cast<uint8_t>(tp.currentTier()));
}

void test_tier_drop_immediate() {
    // Start at FULL (SOC 85)
    tp.evaluate(85.0f, false, false);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(SleepTier::FULL),
                      static_cast<uint8_t>(tp.currentTier()));
    // Drop to NORMAL (SOC 60) — should switch immediately
    tp.evaluate(60.0f, false, false);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(SleepTier::NORMAL),
                      static_cast<uint8_t>(tp.currentTier()));
}

void test_tier_rise_needs_hysteresis() {
    // Start at NORMAL (SOC 55) → drop to ECO (SOC 25)
    tp.evaluate(55.0f, false, false);
    tp.evaluate(25.0f, false, false);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(SleepTier::ECO),
                      static_cast<uint8_t>(tp.currentTier()));

    // Try to recover at exactly boundary (50 %) — hysteresis blocks it
    tp.evaluate(50.0f, false, false);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(SleepTier::ECO),
                      static_cast<uint8_t>(tp.currentTier()));

    // Cross boundary + TIER_HYST_PCT (53 %) — should now rise to NORMAL
    tp.evaluate(53.0f, false, false);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(SleepTier::NORMAL),
                      static_cast<uint8_t>(tp.currentTier()));
}

void test_field_intervals_non_zero() {
    TierPolicy local;
    local.evaluate(85.0f, false, false);
    TEST_ASSERT_GREATER_THAN(0, (int)local.intervalSeconds(false));
}

void test_demo_intervals_shorter_than_field() {
    TierPolicy local;
    local.evaluate(85.0f, false, false);
    TEST_ASSERT_LESS_THAN(local.intervalSeconds(false),
                          local.intervalSeconds(false) + 1);
    TEST_ASSERT_LESS_THAN(local.intervalSeconds(true),
                          local.intervalSeconds(false));
}

void test_restore_preserves_hysteresis() {
    TierPolicy local;
    local.restore(SleepTier::ECO);
    // SOC 50.5 % is >= TIER2_SOC_MIN (50) but < 50 + TIER_HYST_PCT (53), so must stay ECO
    local.evaluate(50.5f, false, false);
    TEST_ASSERT_EQUAL(static_cast<uint8_t>(SleepTier::ECO),
                      static_cast<uint8_t>(local.currentTier()));
}

void test_night_stretches_interval() {
    TierPolicy local;
    local.evaluate(85.0f, false, true);  // FULL: day 60s -> night 300s
    TEST_ASSERT_EQUAL(300U, local.intervalSeconds(false, true));
}

int main(int argc, char** argv) {
    UNITY_BEGIN();
    RUN_TEST(test_tier1_at_high_soc);
    RUN_TEST(test_tier5_at_low_soc);
    RUN_TEST(test_hibernate_overrides_all);
    RUN_TEST(test_tier_drop_immediate);
    RUN_TEST(test_tier_rise_needs_hysteresis);
    RUN_TEST(test_field_intervals_non_zero);
    RUN_TEST(test_demo_intervals_shorter_than_field);
    RUN_TEST(test_restore_preserves_hysteresis);
    RUN_TEST(test_night_stretches_interval);
    return UNITY_END();
}
