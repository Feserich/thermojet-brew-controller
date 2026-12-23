#include <cmath>

#include "brew_input.hpp"
#include "debounce.hpp"
#include "duty.hpp"
#include "unity.h"

using namespace sigproc;

void setUp() {}
void tearDown() {}

static void test_duty_windows()
{
    DutyWindow d;
    TEST_ASSERT_FALSE(d.short_duty().has_value());
    d.push(true);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, d.short_duty().value_or(NAN));

    for (int i = 0; i < 2500; i++) {
        d.push(i % 4 == 0);
    }
    TEST_ASSERT_EQUAL_FLOAT(0.25f, d.short_duty().value_or(NAN));
    TEST_ASSERT_EQUAL_FLOAT(0.25f, d.long_duty().value_or(NAN));

    for (int i = 0; i < 100; i++) {
        d.push(true);
    }
    TEST_ASSERT_EQUAL_FLOAT(1.0f, d.short_duty().value_or(NAN));
    TEST_ASSERT_EQUAL_FLOAT(0.325f, d.long_duty().value_or(NAN));

    d.reset();
    TEST_ASSERT_FALSE(d.long_duty().has_value());
}

static void test_debounce()
{
    Debouncer d{20000, false};
    TEST_ASSERT_FALSE(d.update(true, 0));
    TEST_ASSERT_FALSE(d.update(false, 10000));  // bounce restarts the hold time
    TEST_ASSERT_FALSE(d.update(true, 20000));
    TEST_ASSERT_FALSE(d.update(true, 30000));
    TEST_ASSERT_TRUE(d.update(true, 40000));
    TEST_ASSERT_TRUE(d.update(false, 50000));
    TEST_ASSERT_FALSE(d.update(false, 70000));
}

static bool brew_after(BrewInput &b, int64_t &now, bool sol1, std::optional<float> v24, int steps)
{
    bool brewing = false;
    for (int i = 0; i < steps; i++, now += 10'000) {
        brewing = b.update(sol1, v24, now);
    }
    return brewing;
}

static void test_brew_needs_the_machine_supply()
{
    BrewInput b;
    int64_t now = 0;
    TEST_ASSERT_FALSE(brew_after(b, now, true, std::nullopt, 100));  // no ADC data yet
    TEST_ASSERT_FALSE(brew_after(b, now, true, 0.0f, 100));          // on the bench, only USB
    TEST_ASSERT_FALSE(brew_after(b, now, false, 3.3f, 10));
    TEST_ASSERT_FALSE(brew_after(b, now, true, 3.3f, 2));  // debounced
    TEST_ASSERT_TRUE(brew_after(b, now, true, 3.3f, 1));
    TEST_ASSERT_TRUE(brew_after(b, now, true, std::nullopt, 100));  // a stalled ADC ends no brew
    TEST_ASSERT_TRUE(brew_after(b, now, true, 0.0f, 1));            // nor does a short dip
    TEST_ASSERT_TRUE(brew_after(b, now, true, 3.3f, 1));
    TEST_ASSERT_FALSE(brew_after(b, now, true, 0.0f, 3));  // switched off
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_duty_windows);
    RUN_TEST(test_debounce);
    RUN_TEST(test_brew_needs_the_machine_supply);
    return UNITY_END();
}
