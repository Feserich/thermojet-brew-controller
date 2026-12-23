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

// Gate pulses from `delay` for `length`, in every half-wave. The record of a later half-wave.
static SenseRecord repeated_pulses(uint32_t delay, uint32_t length)
{
    s.reset(T0, false);
    s.edge(T0 + delay, true);
    for (uint32_t i = 1; i < 4; i++) {
        const uint32_t crossing = T0 + i * HALF;
        s.close(crossing);
        s.edge(crossing + delay + length - HALF, false);
        s.edge(crossing + delay, true);
    }
    return s.close(T0 + 4 * HALF);
}

static void test_long_tail_does_not_jump_to_full_power()
{
    // Same firing angle, the pulse ends 0 to 40 % after the crossing
    for (uint32_t tail = 0; tail <= 4 * HALF / 10; tail += 50) {
        const SenseRecord r = repeated_pulses(5000, 5000 + tail);
        TEST_ASSERT_EQUAL_UINT32(tail, r.tail);
        TEST_ASSERT_EQUAL_UINT32(5000, r.lead);
        TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.5f, pump_power(r, HALF));
    }
}

static void test_last_pulse_does_not_count_twice()
{
    s.edge(T0 + 5000, true);
    TEST_ASSERT_TRUE(fired(s.close(T0 + HALF), HALF));
    s.edge(T0 + HALF + 2000, false);
    const SenseRecord r = s.close(T0 + 2 * HALF);
    TEST_ASSERT_FALSE(fired(r, HALF));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, pump_power(r, HALF));
    TEST_ASSERT_EQUAL_UINT32(0, s.close(T0 + 3 * HALF).lead);
}

static void test_pulse_around_the_crossing_is_full_power()
{
    TEST_ASSERT_EQUAL_FLOAT(1.0f, pump_power(repeated_pulses(9500, 2500), HALF));
}

static void test_end_of_continuously_low_is_full_power()
{
    s.edge(T0 + 5000, true);
    s.close(T0 + HALF);
    s.close(T0 + 2 * HALF);
    s.edge(T0 + 2 * HALF + 2000, false);
    const SenseRecord r = s.close(T0 + 3 * HALF);
    TEST_ASSERT_EQUAL_UINT32(HALF, r.lead);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, pump_power(r, HALF));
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

static void test_fired()
{
    TEST_ASSERT_FALSE(fired({.len = HALF}, HALF));
    TEST_ASSERT_TRUE(fired({.len = HALF, .low = 1000, .delay = 5000}, HALF));
    TEST_ASSERT_TRUE(fired({.len = HALF, .low = HALF, .tail = HALF}, HALF));
    // The end of the pulse of the previous half-wave
    TEST_ASSERT_FALSE(fired({.len = HALF, .low = 300, .tail = 300}, HALF));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_gate_pulse);
    RUN_TEST(test_idle_is_zero_power);
    RUN_TEST(test_continuously_low_is_full_power);
    RUN_TEST(test_short_tail_does_not_hide_the_firing_edge);
    RUN_TEST(test_long_tail_does_not_jump_to_full_power);
    RUN_TEST(test_last_pulse_does_not_count_twice);
    RUN_TEST(test_pulse_around_the_crossing_is_full_power);
    RUN_TEST(test_end_of_continuously_low_is_full_power);
    RUN_TEST(test_edge_served_after_the_crossing_is_clamped);
    RUN_TEST(test_power_falls_with_delay);
    RUN_TEST(test_fired);
    return UNITY_END();
}
