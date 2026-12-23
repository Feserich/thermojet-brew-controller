// The parts of main/ without ESP-IDF: inputs of a half-wave -> log sample.
#include <cmath>
#include <vector>

#include "mains_tracker.hpp"
#include "sampler.hpp"
#include "unity.h"

using namespace ctl;

void setUp() {}
void tearDown() {}

static constexpr uint32_t kHalf = capture::kTicksHz / 100;  // 50 Hz

static capture::Halfwave halfwave(uint32_t count, uint32_t heater_history)
{
    capture::Halfwave hw;
    hw.count = count;
    hw.mode = sigproc::ZcMode::Square;
    hw.half_period = kHalf;
    hw.heater_history = heater_history;
    return hw;
}

static void test_tracker_converts()
{
    MainsTracker tracker;
    capture::Halfwave hw = halfwave(1, 1);
    hw.t_us = 1'000;
    hw.pump = {.len = kHalf, .low = kHalf / 10, .delay = kHalf / 2};
    hw.pump_history = 0b101;
    const Mains m = tracker.crossing(hw, 1'150);
    TEST_ASSERT_EQUAL_FLOAT(50.0f, m.hz);
    TEST_ASSERT_TRUE(m.in_range);
    TEST_ASSERT_EQUAL(150, m.latency_us);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 0.5f, m.pump_power);
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 5.0f, m.pump_delay_ms.value_or(NAN));
    TEST_ASSERT_FLOAT_WITHIN(1e-3f, 1.0f, m.pump_low_ms);
    TEST_ASSERT_EQUAL(0b101, m.pump_history);
    TEST_ASSERT_FALSE(m.heater_delay_ms.has_value());

    hw.half_period = capture::kTicksHz / 80;  // 40 Hz
    TEST_ASSERT_FALSE(tracker.crossing(hw, 1'150).in_range);
}

static void test_tracker_counts_missed_halfwaves()
{
    MainsTracker tracker;
    tracker.crossing(halfwave(1, 0b0), 0);
    // `ctl` was late: half-waves 2 to 4 come at once, with the heater on in two of them
    const Mains m = tracker.crossing(halfwave(4, 0b0110), 0);
    TEST_ASSERT_EQUAL_FLOAT(0.5f, m.heater_duty_1s.value_or(NAN));  // 2 of 4
}

static void test_tracker_restarts_after_a_timeout()
{
    MainsTracker tracker;
    for (uint32_t i = 1; i <= 50; i++) {
        tracker.crossing(halfwave(i, UINT32_MAX), 0);
    }
    tracker.timeout(50);
    const Mains m = tracker.crossing(halfwave(51, ~1u), 0);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, m.heater_duty_1s.value_or(NAN));  // only the new half-wave
}

static void test_latency_maximum_expires()
{
    LatencyMax latency;
    TEST_ASSERT_EQUAL(500, latency.update(500));
    for (int i = 0; i < 98; i++) {
        TEST_ASSERT_EQUAL(500, latency.update(10));
    }
    uint32_t last = 0;
    for (int i = 0; i < 102; i++) {
        last = latency.update(10);
    }
    TEST_ASSERT_EQUAL(10, last);
}

// One control step per half-wave at 50 Hz. `change` adapts the inputs of step i.
template <typename Change>
static std::vector<brewlog::Sample> run(int steps, Change change)
{
    Sampler sampler;
    std::vector<brewlog::Sample> samples;
    for (int i = 0; i < steps; i++) {
        Inputs in;
        in.t_us = 1'000'000 + i * 10'000;
        in.halfwaves = i;
        in.mains.emplace();
        in.mains->zc_mode = sigproc::ZcMode::Square;
        in.mains->hz = 50.0f;
        change(i, in);
        if (const auto s = sampler.step(in)) {
            samples.push_back(*s);
        }
    }
    return samples;
}

// The pump triac fires at full conduction in every other half-wave.
static void test_sampler_shows_skipped_pump_halfwaves()
{
    const auto samples = run(41, [](int i, Inputs &in) {
        in.mains->pump_power = i % 2 ? 1.0f : 0.0f;
        in.mains->pump_history = i % 2 ? 0x55555555u : 0xAAAAAAAAu;
        in.mains->heater_history = UINT32_MAX;
    });
    TEST_ASSERT_EQUAL(9, samples.size());
    for (size_t k = 1; k < samples.size(); k++) {
        const auto &s = samples[k];
        TEST_ASSERT_EQUAL(5, s.halfwaves);
        TEST_ASSERT_EQUAL(0b11111, s.stm32_mask);
        TEST_ASSERT_EQUAL(k % 2 ? 0b10101 : 0b01010, s.pump_mask);
        TEST_ASSERT_FLOAT_WITHIN(1e-6f, k % 2 ? 0.6f : 0.4f, s.pump_power);
    }
}

static void test_sampler_averages_ef1()
{
    const auto samples = run(11, [](int i, Inputs &in) {
        in.ef1 = Ef1{.hz = 100.0f, .duty = static_cast<float>(i) / 10.0f};
    });
    TEST_ASSERT_EQUAL(3, samples.size());
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.3f, samples[1].ef1_duty);  // steps 1 to 5
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.8f, samples[2].ef1_duty);  // steps 6 to 10
}

static void test_sampler_without_mains()
{
    const auto samples = run(11, [](int i, Inputs &in) {
        in.mains.reset();
        in.halfwaves = 0;
        in.zc_timeouts = 7 + i;
        in.zc_raw_hz = 50.0f;
        in.zc_raw_duty = 0.2f;
    });
    const auto &s = samples.back();
    TEST_ASSERT_EQUAL(0, s.halfwaves);
    TEST_ASSERT_EQUAL(0, s.zc_mode);
    TEST_ASSERT_EQUAL(5, s.zc_timeouts);
    TEST_ASSERT_TRUE(std::isnan(s.mains_hz) && std::isnan(s.pump_power) && std::isnan(s.ef1_duty));
    TEST_ASSERT_EQUAL_FLOAT(50.0f, s.zc_raw_hz);
    TEST_ASSERT_EQUAL_FLOAT(0.2f, s.zc_raw_duty);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_tracker_converts);
    RUN_TEST(test_tracker_counts_missed_halfwaves);
    RUN_TEST(test_tracker_restarts_after_a_timeout);
    RUN_TEST(test_latency_maximum_expires);
    RUN_TEST(test_sampler_shows_skipped_pump_halfwaves);
    RUN_TEST(test_sampler_averages_ef1);
    RUN_TEST(test_sampler_without_mains);
    return UNITY_END();
}
