#include <cmath>

#include "pulse.hpp"
#include "unity.h"

using namespace sigproc;

static constexpr uint32_t HZ = 1000000;  // 1 tick = 1 us

static PulseMeter m;

void setUp() { m = PulseMeter{1000}; }
void tearDown() {}

static void test_period_and_duty()
{
    m.edge(0xFFFFFF00u, true, 0);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, m.reading().rate_hz(HZ, 0));
    TEST_ASSERT_FALSE(m.reading().duty().has_value());
    m.edge(0xFFFFFF00u + 2500u, false, 2500);
    TEST_ASSERT_TRUE(m.edge(0xFFFFFF00u + 10000u, true, 10000));
    TEST_ASSERT_EQUAL_FLOAT(0.25f, m.reading().duty().value_or(NAN));
    TEST_ASSERT_EQUAL_FLOAT(100.0f, m.reading().rate_hz(HZ, 10000));
}

static void test_rate_decays_when_pulses_stop()
{
    m.edge(0, true, 0);
    m.edge(10000, true, 10000);
    TEST_ASSERT_EQUAL_FLOAT(100.0f, m.reading().rate_hz(HZ, 15000));
    TEST_ASSERT_EQUAL_FLOAT(10.0f, m.reading().rate_hz(HZ, 110000));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, m.reading().rate_hz(HZ, 1010000));
}

static void test_glitch_is_ignored()
{
    m.edge(0, true, 0);
    TEST_ASSERT_FALSE(m.edge(50, true, 50));
    m.edge(10000, true, 10000);
    TEST_ASSERT_EQUAL_UINT32(2, m.reading().count);
    TEST_ASSERT_EQUAL_UINT32(10000, m.reading().period);
}

// After a pause longer than the counter range, the tick difference is meaningless.
static void test_long_gap_restarts()
{
    m.edge(0, true, 0);
    m.edge(10000, true, 10000);
    m.edge(15000, true, 60000000);
    TEST_ASSERT_EQUAL_UINT32(0, m.reading().period);
    TEST_ASSERT_EQUAL_UINT32(3, m.reading().count);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_period_and_duty);
    RUN_TEST(test_rate_decays_when_pulses_stop);
    RUN_TEST(test_glitch_is_ignored);
    RUN_TEST(test_long_gap_restarts);
    return UNITY_END();
}
