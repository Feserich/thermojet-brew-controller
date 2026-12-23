#include <algorithm>
#include <cmath>

#include "plateau.hpp"
#include "unity.h"

using namespace sigproc;

// Synthetic pin 20: two levels through the 1 ms input RC, sampled at 1 kHz, with noise.
struct Wave {
    float a, b;            // ratio in state A / B
    int len_a_us, len_b_us;
    float noise;           // peak
};

static PlateauSorter p;
static int64_t now;
static int64_t phase_us;
static float node;
static uint32_t rng;
static int updates;
static float worst;

void setUp()
{
    p = {};
    now = 1000000;
    phase_us = 0;
    node = 0.0f;
    rng = 1;
    updates = 0;
    worst = 0.0f;
}
void tearDown() {}

static float noise(float peak)
{
    rng = rng * 1664525u + 1013904223u;
    return peak * (static_cast<float>(rng >> 16) / 32768.0f - 1.0f);
}

static void run(const Wave &w, int ms)
{
    const int64_t cycle = w.len_a_us + w.len_b_us;
    for (int i = 0; i < ms; i++) {
        for (int k = 0; k < 20; k++) {  // 50 us steps of the RC
            phase_us = (phase_us + 50) % cycle;
            const float target = phase_us < w.len_a_us ? w.a : w.b;
            node += (target - node) * (1.0f - std::exp(-0.05f));
        }
        now += 1000;
        if (p.push(now, node + noise(w.noise))) {
            updates++;
            worst = std::max(worst, std::fabs(p.reading()->ratio - w.a));
        }
    }
}

// Room temperature, espresso and steaming levels from docs/hardware_plan.md §2.4
static void test_measured_levels()
{
    const Wave waves[] = {
        {0.032f, 0.435f, 57000, 50000, 0.002f},
        {0.290f, 0.839f, 57300, 50700, 0.004f},
        {0.548f, 0.935f, 60100, 64900, 0.004f},
    };
    for (const Wave &w : waves) {
        setUp();
        run(w, 3000);
        TEST_ASSERT_GREATER_OR_EQUAL(22, updates);
        TEST_ASSERT_LESS_THAN_FLOAT(0.0015f, worst);
        TEST_ASSERT_FLOAT_WITHIN(0.002f, w.b, p.reading()->ratio_b);
        TEST_ASSERT_INT_WITHIN(2000, w.len_a_us, p.reading()->length_us);
        TEST_ASSERT_FALSE(p.lost(now));
    }
}

static void test_timestamp_is_plateau_centre()
{
    const Wave w{0.3f, 0.8f, 50000, 50000, 0.0f};
    run(w, 1000);  // ends at phase 0: the last A plateau was 100 ms .. 50 ms ago
    TEST_ASSERT_INT_WITHIN(2000, 75000, static_cast<int>(now - p.reading()->t_us));
}

static void test_constant_input_is_lost()
{
    const Wave w{0.3f, 0.3f, 50000, 50000, 0.002f};
    run(w, 2000);
    TEST_ASSERT_EQUAL(0, updates);
    TEST_ASSERT_TRUE(p.lost(now));
}

static void test_loss_after_500_ms_and_recovery()
{
    const Wave w{0.3f, 0.8f, 50000, 50000, 0.002f};
    const Wave stuck{0.3f, 0.3f, 50000, 50000, 0.002f};
    run(w, 1000);
    run(stuck, 400);
    TEST_ASSERT_FALSE(p.lost(now));
    run(stuck, 200);
    TEST_ASSERT_TRUE(p.lost(now));
    run(w, 400);
    TEST_ASSERT_FALSE(p.lost(now));
}

static void test_wrong_plateau_length_is_rejected()
{
    const Wave fast{0.3f, 0.8f, 15000, 15000, 0.0f};
    const Wave slow{0.3f, 0.8f, 120000, 120000, 0.0f};
    run(fast, 1000);
    TEST_ASSERT_EQUAL(0, updates);
    setUp();
    run(slow, 2000);
    TEST_ASSERT_EQUAL(0, updates);
    TEST_ASSERT_TRUE(p.lost(now));
}

// A spike may cost a plateau, but must never corrupt or swap a reading.
static void test_spikes_do_not_corrupt()
{
    const Wave w{0.3f, 0.8f, 50000, 50000, 0.002f};
    for (int i = 0; i < 40; i++) {
        run(w, 137);
        now += 1000;
        p.push(now, i % 2 ? 0.95f : 0.05f);
    }
    TEST_ASSERT_GREATER_THAN(10, updates);
    TEST_ASSERT_LESS_THAN_FLOAT(0.003f, worst);
}

static void test_dropped_and_invalid_samples_restart()
{
    const Wave w{0.3f, 0.8f, 50000, 50000, 0.002f};
    run(w, 1000);
    now += 30000;
    TEST_ASSERT_FALSE(p.push(now, NAN));
    run(w, 1000);
    TEST_ASSERT_LESS_THAN_FLOAT(0.0015f, worst);
    TEST_ASSERT_FALSE(p.lost(now));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_measured_levels);
    RUN_TEST(test_timestamp_is_plateau_centre);
    RUN_TEST(test_constant_input_is_lost);
    RUN_TEST(test_loss_after_500_ms_and_recovery);
    RUN_TEST(test_wrong_plateau_length_is_rejected);
    RUN_TEST(test_spikes_do_not_corrupt);
    RUN_TEST(test_dropped_and_invalid_samples_restart);
    return UNITY_END();
}
