#include <cmath>

#include "ntc.hpp"
#include "unity.h"

using namespace sigproc;

static constexpr NtcParams P;

void setUp() {}
void tearDown() {}

static void test_r25_is_25_degc()
{
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 25.0f, ntc_temp_c(48600.0f, P).value_or(NAN));
}

// Readings from docs/measurements.md
static void test_measured_points()
{
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 0.0f, ntc_temp_c(160000.0f, P).value_or(NAN));
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 21.0f, ntc_temp_c(58000.0f, P).value_or(NAN));
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 98.4f, ntc_temp_c(3700.0f, P).value_or(NAN));
}

static void test_invalid_input_is_nan()
{
    constexpr NtcParams zero_beta{.beta_k = 0.0f};
    constexpr NtcParams zero_r25{.r25_ohm = 0.0f};

    TEST_ASSERT_FALSE(ntc_temp_c(0.0f, P).has_value());
    TEST_ASSERT_FALSE(ntc_temp_c(-1.0f, P).has_value());
    TEST_ASSERT_FALSE(ntc_temp_c(INFINITY, P).has_value());
    TEST_ASSERT_FALSE(ntc_temp_c(NAN, P).has_value());
    TEST_ASSERT_FALSE(ntc_temp_c(48600.0f, zero_beta).has_value());
    TEST_ASSERT_FALSE(ntc_temp_c(48600.0f, zero_r25).has_value());
}

// Scope readings from docs/hardware_plan.md §2.4
static void test_ntc1_divider()
{
    TEST_ASSERT_FLOAT_WITHIN(100.0f, 5400.0f, ntc_r_high_side(0.9f / 3.1f, 2200.0f).value_or(NAN));
    TEST_ASSERT_FLOAT_WITHIN(100.0f, 1800.0f, ntc_r_high_side(1.7f / 3.1f, 2200.0f).value_or(NAN));
}

// Bench check from docs/hardware_plan.md §3.3: 4.7 kOhm in the jack reads about 1.06 V
static void test_probe_divider()
{
    TEST_ASSERT_FLOAT_WITHIN(50.0f, 4700.0f, ntc_r_low_side(1.055f / 3.3f, 10000.0f).value_or(NAN));
}

static void test_divider_out_of_range_is_nan()
{
    constexpr float bad[] = {0.0f, 1.0f, -0.1f, 1.1f, NAN};
    for (const float ratio : bad) {
        TEST_ASSERT_FALSE(ntc_r_high_side(ratio, 2200.0f).has_value());
        TEST_ASSERT_FALSE(ntc_r_low_side(ratio, 10000.0f).has_value());
    }
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_r25_is_25_degc);
    RUN_TEST(test_measured_points);
    RUN_TEST(test_invalid_input_is_nan);
    RUN_TEST(test_ntc1_divider);
    RUN_TEST(test_probe_divider);
    RUN_TEST(test_divider_out_of_range_is_nan);
    return UNITY_END();
}
