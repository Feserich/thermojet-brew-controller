#include <cmath>
#include <vector>

#include "flow_cal.hpp"
#include "ntc_map.hpp"
#include "params.hpp"
#include "unity.h"

using namespace sigproc;

void setUp() {}
void tearDown() {}

static float puck(const NtcMap &map, float ntc_c)
{
    return map.puck_c(ntc_c).value_or(NAN);
}

static void test_map_is_empty_until_calibrated()
{
    TEST_ASSERT_FALSE(NtcMap{}.puck_c(93.0f).has_value());
}

static void test_map()
{
    constexpr NtcMap map{.offset_k = -2.0f, .slope = 0.1f, .curve = 0.01f};
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 91.0f, puck(map, 93.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 103.0f - 2.0f + 1.0f + 1.0f, puck(map, 103.0f));
}

static void test_map_keeps_the_correction_outside_the_range()
{
    constexpr NtcMap map{.offset_k = 1.0f, .slope = 0.2f, .curve = -0.01f};
    const float low = puck(map, NtcMap::kMinC) - NtcMap::kMinC;
    const float high = puck(map, NtcMap::kMaxC) - NtcMap::kMaxC;
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 20.0f + low, puck(map, 20.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 130.0f + high, puck(map, 130.0f));
}

// The parameter limits must exclude maps in which a hotter NTC1 means a colder puck.
static void test_map_rises_within_the_parameter_limits()
{
    const auto *slope = config::find_field("cal", "ntc1_map_slope");
    const auto *curve = config::find_field("cal", "ntc1_map_curve");
    TEST_ASSERT_NOT_NULL(slope);
    TEST_ASSERT_NOT_NULL(curve);
    for (const float s : {slope->min, slope->max}) {
        for (const float c : {curve->min, curve->max}) {
            const NtcMap map{.slope = s, .curve = c};
            for (float t = 70.0f; t < 115.0f; t += 0.5f) {
                TEST_ASSERT_TRUE(puck(map, t + 0.5f) > puck(map, t));
            }
        }
    }
}

static void test_fit_line()
{
    constexpr NtcMap map{.offset_k = -4.0f, .slope = -0.08f};
    std::vector<NtcPoint> points;
    for (const float t : {86.0f, 93.5f, 101.0f}) {
        points.push_back({t, puck(map, t)});
    }
    const auto fit = fit_ntc_map(points);
    TEST_ASSERT_TRUE(fit.has_value());
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, map.offset_k, fit->offset_k);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, map.slope, fit->slope);
}

static void test_fit_of_close_points_is_an_offset()
{
    constexpr NtcPoint points[] = {{92.0f, 90.0f}, {94.0f, 93.0f}};
    const auto fit = fit_ntc_map(points);
    TEST_ASSERT_TRUE(fit.has_value());
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, -1.5f, fit->offset_k);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, fit->slope);
    TEST_ASSERT_FALSE(fit_ntc_map({}).has_value());
}

static void test_flow_runs()
{
    FlowCalibration cal;
    TEST_ASSERT_FALSE(cal.ppml().has_value());
    TEST_ASSERT_FALSE(cal.stop(1000, 100.0f));  // not started

    cal.start(0xFFFFFF00u);  // the counter wraps during the run
    TEST_ASSERT_TRUE(cal.running());
    TEST_ASSERT_EQUAL(0x140, cal.pulses(0x40));
    TEST_ASSERT_TRUE(cal.stop(0x40, 160.0f));
    TEST_ASSERT_FALSE(cal.running());
    TEST_ASSERT_EQUAL(0, cal.pulses(0x50));

    cal.start(500);
    TEST_ASSERT_TRUE(cal.stop(700, 80.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 2.25f, cal.ppml().value_or(NAN));

    cal.remove_last();
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 2.0f, cal.ppml().value_or(NAN));
    cal.remove_last();
    cal.remove_last();
    TEST_ASSERT_EQUAL(0, cal.runs().size());
}

static void test_flow_run_refuses_nonsense()
{
    FlowCalibration cal;
    cal.start(0);
    TEST_ASSERT_FALSE(cal.stop(FlowCalibration::kMinPulses - 1, 50.0f));
    for (const float grams : {0.0f, -5.0f, NAN, INFINITY}) {
        TEST_ASSERT_FALSE(cal.stop(100, grams));
    }
    TEST_ASSERT_TRUE(cal.running());
    for (size_t i = 0; i < FlowCalibration::kMaxRuns; i++) {
        cal.start(0);
        TEST_ASSERT_TRUE(cal.stop(100, 50.0f));
    }
    cal.start(0);
    TEST_ASSERT_FALSE(cal.stop(100, 50.0f));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_map_is_empty_until_calibrated);
    RUN_TEST(test_map);
    RUN_TEST(test_map_keeps_the_correction_outside_the_range);
    RUN_TEST(test_map_rises_within_the_parameter_limits);
    RUN_TEST(test_fit_line);
    RUN_TEST(test_fit_of_close_points_is_an_offset);
    RUN_TEST(test_flow_runs);
    RUN_TEST(test_flow_run_refuses_nonsense);
    return UNITY_END();
}
