#include "link_policy.hpp"
#include "unity.h"

using net::LinkPolicy;
using Station = LinkPolicy::Station;

void setUp() {}
void tearDown() {}

static void test_without_credentials_the_ap_opens_at_once()
{
    LinkPolicy policy;
    const auto out = policy.step({.now_ms = 1000});
    TEST_ASSERT_TRUE(out.access_point);
    TEST_ASSERT_TRUE(out.station == Station::Keep);
}

static void test_connects_at_once_and_opens_the_ap_after_30_s()
{
    LinkPolicy policy;
    auto out = policy.step({.now_ms = 1000, .has_ssid = true});
    TEST_ASSERT_TRUE(out.station == Station::Connect);
    TEST_ASSERT_FALSE(out.access_point);
    TEST_ASSERT_FALSE(policy.step({.now_ms = 29'000, .has_ssid = true}).access_point);
    TEST_ASSERT_TRUE(policy.step({.now_ms = 30'000, .has_ssid = true}).access_point);
}

static void test_ap_closes_when_online_and_reopens_30_s_after_a_loss()
{
    LinkPolicy policy;
    TEST_ASSERT_TRUE(policy.step({.now_ms = 40'000, .has_ssid = true}).access_point);
    TEST_ASSERT_FALSE(
        policy.step({.now_ms = 50'000, .has_ssid = true, .busy = true, .online = true}).access_point);
    TEST_ASSERT_FALSE(policy.step({.now_ms = 79'000, .has_ssid = true}).access_point);
    TEST_ASSERT_TRUE(policy.step({.now_ms = 80'000, .has_ssid = true}).access_point);
}

static void test_retry_interval()
{
    LinkPolicy policy;
    policy.step({.now_ms = 1000, .has_ssid = true});
    TEST_ASSERT_TRUE(policy.step({.now_ms = 5000, .has_ssid = true}).station == Station::Keep);
    TEST_ASSERT_TRUE(policy.step({.now_ms = 6000, .has_ssid = true}).station == Station::Connect);
}

static void test_hanging_attempt_is_ended()
{
    LinkPolicy policy;
    policy.step({.now_ms = 1000, .has_ssid = true});
    TEST_ASSERT_TRUE(policy.step({.now_ms = 20'000, .has_ssid = true, .busy = true}).station ==
                     Station::Keep);
    TEST_ASSERT_TRUE(policy.step({.now_ms = 21'000, .has_ssid = true, .busy = true}).station ==
                     Station::Disconnect);
    TEST_ASSERT_TRUE(policy.step({.now_ms = 22'000, .has_ssid = true}).station == Station::Connect);
}

static void test_used_ap_is_not_disturbed()
{
    LinkPolicy policy;
    policy.step({.now_ms = 40'000, .has_ssid = true});
    TEST_ASSERT_TRUE(
        policy.step({.now_ms = 100'000, .has_ssid = true, .ap_in_use = true}).station ==
        Station::Keep);
    TEST_ASSERT_TRUE(
        policy.step({.now_ms = 340'000, .has_ssid = true, .ap_in_use = true}).station ==
        Station::Connect);
}

static void test_new_credentials_are_tried_at_once()
{
    LinkPolicy policy;
    policy.step({.now_ms = 40'000, .has_ssid = true, .ap_in_use = true});
    policy.restart();
    // The attempt with the old ones is still running.
    TEST_ASSERT_TRUE(
        policy.step({.now_ms = 41'000, .has_ssid = true, .busy = true, .ap_in_use = true}).station ==
        Station::Disconnect);
    const auto out = policy.step({.now_ms = 42'000, .has_ssid = true, .ap_in_use = true});
    TEST_ASSERT_TRUE(out.station == Station::Connect);
    TEST_ASSERT_TRUE(out.access_point);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_without_credentials_the_ap_opens_at_once);
    RUN_TEST(test_connects_at_once_and_opens_the_ap_after_30_s);
    RUN_TEST(test_ap_closes_when_online_and_reopens_30_s_after_a_loss);
    RUN_TEST(test_retry_interval);
    RUN_TEST(test_hanging_attempt_is_ended);
    RUN_TEST(test_used_ap_is_not_disturbed);
    RUN_TEST(test_new_credentials_are_tried_at_once);
    return UNITY_END();
}
