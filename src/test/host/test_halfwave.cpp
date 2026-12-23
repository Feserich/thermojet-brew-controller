#include "halfwave.hpp"
#include "unity.h"

using namespace sigproc;

static constexpr uint32_t HALF = 10000;

static constexpr uint32_t T0 = 0xFFFFF000;  // wraps within the first half-wave
static HalfwaveSense s;

void setUp() { s.reset(T0, false); }
void tearDown() {}

static void test_gate_pulse()
{
    s.edge(T0 + 5000, true);
    s.edge(T0 + 6000, false);
    const SenseRecord r = s.close(T0 + HALF);
    TEST_ASSERT_EQUAL_UINT32(HALF, r.len);
    TEST_ASSERT_EQUAL_UINT32(1000, r.low);
    TEST_ASSERT_EQUAL_UINT32(5000, r.delay);
    TEST_ASSERT_EQUAL_UINT32(0, r.tail);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.5f, pump_power(r, HALF));
}

static void test_idle_is_zero_power()
{
    const SenseRecord r = s.close(T0 + HALF);
    TEST_ASSERT_EQUAL_UINT32(SenseRecord::kNoEdge, r.delay);
    TEST_ASSERT_EQUAL_UINT32(0, r.low);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, pump_power(r, HALF));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, pump_power(r, 0));
}

static void test_continuously_low_is_full_power()
{
    s.edge(T0 + 100, true);
    s.close(T0 + HALF);
    const SenseRecord r = s.close(T0 + 2 * HALF);
    TEST_ASSERT_EQUAL_UINT32(HALF, r.low);
    TEST_ASSERT_EQUAL_UINT32(HALF, r.tail);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, pump_power(r, HALF));
}

static void test_short_tail_does_not_hide_the_firing_edge()
{
    s.edge(T0 + 5000, true);
    s.close(T0 + HALF);
    s.edge(T0 + HALF + 300, false);
    s.edge(T0 + HALF + 5000, true);
    const SenseRecord r = s.close(T0 + 2 * HALF);
    TEST_ASSERT_EQUAL_UINT32(300, r.tail);
    TEST_ASSERT_EQUAL_UINT32(5000, r.delay);
    TEST_ASSERT_EQUAL_UINT32(5300, r.low);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.5f, pump_power(r, HALF));
}

static void test_edge_served_after_the_crossing_is_clamped()
{
    s.close(T0 + HALF);
    s.edge(T0 + HALF - 5, true);
    const SenseRecord r = s.close(T0 + 2 * HALF);
    TEST_ASSERT_EQUAL_UINT32(0, r.delay);
    TEST_ASSERT_EQUAL_UINT32(HALF, r.low);
}

static void test_power_falls_with_delay()
{
    float last = 1.01f;
    for (uint32_t d = 0; d <= HALF; d += 500) {
        const SenseRecord r{.len = HALF, .delay = d};
        const float p = pump_power(r, HALF);
        TEST_ASSERT_TRUE(p >= 0.0f && p <= 1.0f && p < last);
        last = p;
    }
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_gate_pulse);
    RUN_TEST(test_idle_is_zero_power);
    RUN_TEST(test_continuously_low_is_full_power);
    RUN_TEST(test_short_tail_does_not_hide_the_firing_edge);
    RUN_TEST(test_edge_served_after_the_crossing_is_clamped);
    RUN_TEST(test_power_falls_with_delay);
    return UNITY_END();
}
