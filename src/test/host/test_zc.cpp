#include <initializer_list>

#include "unity.h"
#include "zc.hpp"

using namespace sigproc;

static constexpr uint32_t HZ = 80000000;
static constexpr uint32_t MS = HZ / 1000;
static constexpr uint32_t US = HZ / 1000000;

static ZcDecoder z{HZ};
static uint32_t t;
static int crossings;

void setUp()
{
    z = ZcDecoder{HZ};
    t = 0xFFFFFFFFu - 25u * MS;  // the tick counter wraps during every test
    crossings = 0;
}
void tearDown() {}

static void cycles(int n, uint32_t high, uint32_t low)
{
    for (int i = 0; i < n; i++) {
        crossings += z.edge(t, true);
        t += high;
        crossings += z.edge(t, false);
        t += low;
    }
}

static void test_square_50hz()
{
    cycles(3, 10 * MS, 10 * MS);
    TEST_ASSERT_TRUE(z.mode() == ZcMode::Square);
    TEST_ASSERT_EQUAL_UINT32(10 * MS, z.half_period());
    crossings = 0;
    cycles(50, 10 * MS, 10 * MS);
    TEST_ASSERT_EQUAL(100, crossings);
}

static void test_square_60hz_asymmetric()
{
    cycles(3, 7 * MS, 9667 * US);
    crossings = 0;
    cycles(60, 7 * MS, 9667 * US);
    TEST_ASSERT_EQUAL(120, crossings);
    TEST_ASSERT_UINT32_WITHIN(10 * US, 8333 * US, z.half_period());
}

static void test_square_parity_follows_level()
{
    cycles(4, 10 * MS, 10 * MS);
    TEST_ASSERT_TRUE(z.edge(t, true));
    TEST_ASSERT_TRUE(z.parity());
    TEST_ASSERT_TRUE(z.edge(t + 10 * MS, false));
    TEST_ASSERT_FALSE(z.parity());
}

static void test_pulse_100hz()
{
    cycles(3, 1 * MS, 9 * MS);
    TEST_ASSERT_TRUE(z.mode() == ZcMode::Pulse);
    crossings = 0;
    const bool parity = z.parity();
    cycles(1, 1 * MS, 9 * MS);
    TEST_ASSERT_EQUAL(1, crossings);
    TEST_ASSERT_NOT_EQUAL(parity, z.parity());
    TEST_ASSERT_EQUAL_UINT32(10 * MS, z.half_period());
}

static void test_implausible_frequency_never_locks()
{
    cycles(50, 1 * MS, 1 * MS);
    cycles(20, 50 * MS, 50 * MS);
    TEST_ASSERT_EQUAL(0, crossings);
    TEST_ASSERT_EQUAL_UINT32(0, z.half_period());
}

static void test_edge_bounce_is_ignored()
{
    cycles(4, 10 * MS, 10 * MS);
    crossings = 0;
    for (int i = 0; i < 10; i++) {
        for (int level = 1; level >= 0; level--) {
            crossings += z.edge(t, level);
            crossings += z.edge(t + 20 * US, !level);
            crossings += z.edge(t + 40 * US, level);
            t += 10 * MS;
        }
    }
    TEST_ASSERT_EQUAL(20, crossings);
    TEST_ASSERT_TRUE(z.mode() == ZcMode::Square);
}

// A spike anywhere in the cycle must not unlock, add crossings, or open a gap > 30 ms.
static void test_single_spike_keeps_lock()
{
    for (uint32_t at = 1; at < 20; at++) {
        if (at == 10) {
            continue;
        }
        setUp();
        cycles(4, 10 * MS, 10 * MS);
        const bool high = at < 10;
        uint32_t last = t - 10 * MS;  // the crossing that ended the last cycle
        uint32_t gap = 0;
        int n = 0;
        for (uint32_t ms = 0; ms < 200; ms++) {
            bool hit = false;
            if (ms % 10 == 0) {
                hit = z.edge(t, ms % 20 == 0);
            } else if (ms == at) {
                hit = z.edge(t, !high);
                hit |= z.edge(t + 30 * US, high);
            }
            if (hit) {
                n++;
                gap = t - last > gap ? t - last : gap;
                last = t;
            }
            t += MS;
        }
        TEST_ASSERT_TRUE(z.mode() == ZcMode::Square);
        TEST_ASSERT_LESS_OR_EQUAL(20, n);
        TEST_ASSERT_LESS_THAN_UINT32(30 * MS, gap);
    }
}

// Every duty must give either all crossings or no lock, never only half of the crossings.
static void test_uneven_square_does_not_lock()
{
    for (uint32_t high = 2; high <= 18; high++) {
        setUp();
        cycles(5, high * MS, (20 - high) * MS);
        crossings = 0;
        cycles(50, high * MS, (20 - high) * MS);
        const bool usable = high >= 7 && high <= 13;
        TEST_ASSERT_EQUAL(usable ? 100 : 0, crossings);
        TEST_ASSERT_TRUE(z.mode() == (usable ? ZcMode::Square : ZcMode::Unlocked));
    }
}

static void test_square_that_becomes_uneven_unlocks()
{
    cycles(4, 10 * MS, 10 * MS);
    cycles(5, 3 * MS, 17 * MS);
    TEST_ASSERT_TRUE(z.mode() == ZcMode::Unlocked);
    cycles(5, 10 * MS, 10 * MS);
    TEST_ASSERT_TRUE(z.mode() == ZcMode::Square);
}

static void test_recovers_after_a_dropout()
{
    cycles(4, 10 * MS, 10 * MS);
    for (const uint32_t pause : {30u, 200u, 5000u}) {
        t += pause * MS;
        cycles(5, 10 * MS, 10 * MS);
        crossings = 0;
        cycles(20, 10 * MS, 10 * MS);
        TEST_ASSERT_EQUAL(40, crossings);
        TEST_ASSERT_EQUAL_UINT32(10 * MS, z.half_period());
    }
}

static void test_relock_on_other_waveform()
{
    cycles(4, 10 * MS, 10 * MS);
    cycles(8, 1 * MS, 9 * MS);
    TEST_ASSERT_TRUE(z.mode() == ZcMode::Pulse);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_square_50hz);
    RUN_TEST(test_square_60hz_asymmetric);
    RUN_TEST(test_square_parity_follows_level);
    RUN_TEST(test_pulse_100hz);
    RUN_TEST(test_implausible_frequency_never_locks);
    RUN_TEST(test_edge_bounce_is_ignored);
    RUN_TEST(test_single_spike_keeps_lock);
    RUN_TEST(test_uneven_square_does_not_lock);
    RUN_TEST(test_square_that_becomes_uneven_unlocks);
    RUN_TEST(test_recovers_after_a_dropout);
    RUN_TEST(test_relock_on_other_waveform);
    return UNITY_END();
}
