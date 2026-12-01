// ============================================================
//  SEHIN — test/test_rpm_math
// ============================================================

#include <unity.h>
#include "../../lib/core_logic/rpm_math.h"

void setUp()    { }
void tearDown() { }

void test_rpm_basic_one_magnet() {
    // 14 pulses in 1000 ms, 1 magnet → 840 RPM
    uint32_t rpm = pulsesToRpm(14, 1000, 1);
    TEST_ASSERT_EQUAL(840, rpm);
}

void test_rpm_two_magnets() {
    // 28 pulses in 1000 ms, 2 magnets → 840 RPM
    uint32_t rpm = pulsesToRpm(28, 1000, 2);
    TEST_ASSERT_EQUAL(840, rpm);
}

void test_rpm_zero_pulses() {
    TEST_ASSERT_EQUAL(0, pulsesToRpm(0, 1000, 1));
}

void test_rpm_zero_window_safe() {
    TEST_ASSERT_EQUAL(0, pulsesToRpm(10, 0, 1));
}

void test_rpm_zero_magnets_safe() {
    TEST_ASSERT_EQUAL(0, pulsesToRpm(10, 1000, 0));
}

void test_rpm_longer_window() {
    // 7 pulses in 500 ms, 1 magnet → 840 RPM
    uint32_t rpm = pulsesToRpm(7, 500, 1);
    TEST_ASSERT_EQUAL(840, rpm);
}

int main(int argc, char** argv) {
    UNITY_BEGIN();
    RUN_TEST(test_rpm_basic_one_magnet);
    RUN_TEST(test_rpm_two_magnets);
    RUN_TEST(test_rpm_zero_pulses);
    RUN_TEST(test_rpm_zero_window_safe);
    RUN_TEST(test_rpm_zero_magnets_safe);
    RUN_TEST(test_rpm_longer_window);
    return UNITY_END();
}
