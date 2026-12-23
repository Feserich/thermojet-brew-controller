#include <string>

#include "json.hpp"
#include "settings.hpp"
#include "unity.h"

using namespace net;

void setUp() {}
void tearDown() {}

static std::expected<Settings, std::string> apply(const std::string &text, const Settings &base = {})
{
    const json::Ptr root{cJSON_Parse(text.c_str())};
    return settings_from_json(root.get(), base);
}

static bool accepts(const char *name, const std::string &value)
{
    return apply("{\"" + std::string(name) + "\":\"" + value + "\"}").has_value();
}

static void test_partial_update()
{
    Settings base;
    base.token.assign("secret-token");
    base.password.assign("old-password");
    const auto s = apply(R"({"ssid":"home","password":""})", base);
    TEST_ASSERT_TRUE(s.has_value());
    TEST_ASSERT_EQUAL_STRING("home", s->ssid.c_str());
    TEST_ASSERT_TRUE(s->password.empty());
    TEST_ASSERT_EQUAL_STRING("secret-token", s->token.c_str());
}

static void test_limits()
{
    TEST_ASSERT_TRUE(accepts("ssid", std::string(32, 'x')));
    TEST_ASSERT_FALSE(accepts("ssid", std::string(33, 'x')));

    TEST_ASSERT_TRUE(accepts("password", ""));
    TEST_ASSERT_FALSE(accepts("password", "1234567"));
    TEST_ASSERT_TRUE(accepts("password", std::string(63, 'x')));
    TEST_ASSERT_FALSE(accepts("password", std::string(64, 'x')));  // 64 = raw key, hex only
    TEST_ASSERT_TRUE(accepts("password", std::string(64, 'a')));

    TEST_ASSERT_FALSE(accepts("ap_password", ""));
    TEST_ASSERT_TRUE(accepts("ap_password", std::string(63, 'x')));
    TEST_ASSERT_FALSE(accepts("ap_password", std::string(64, 'a')));

    TEST_ASSERT_FALSE(accepts("token", ""));
    TEST_ASSERT_FALSE(accepts("token", "with space"));
    TEST_ASSERT_TRUE(accepts("token", std::string(64, 'x')));

    TEST_ASSERT_TRUE(accepts("hostname", "sage-ctl"));
    TEST_ASSERT_FALSE(accepts("hostname", ""));
    TEST_ASSERT_FALSE(accepts("hostname", "-sage"));
    TEST_ASSERT_FALSE(accepts("hostname", "Sage.local"));

    TEST_ASSERT_TRUE(accepts("ntp_server", ""));
    TEST_ASSERT_TRUE(accepts("ntp_server", "192.168.1.10"));
    TEST_ASSERT_TRUE(accepts("ntp_server", "ntp.home.lan"));
    TEST_ASSERT_FALSE(accepts("ntp_server", "ntp://home"));
    TEST_ASSERT_FALSE(accepts("ntp_server", std::string(64, 'x')));
}

static void test_bad_json_is_rejected()
{
    TEST_ASSERT_FALSE(apply("not json").has_value());
    TEST_ASSERT_FALSE(apply("[]").has_value());
    TEST_ASSERT_FALSE(apply(R"({"ssid":1})").has_value());
    TEST_ASSERT_FALSE(apply(R"({"sid":"home"})").has_value());
}

static void test_token()
{
    TEST_ASSERT_TRUE(token_matches("Bearer secret-token", "secret-token"));
    TEST_ASSERT_FALSE(token_matches("Bearer secret-tokeN", "secret-token"));
    TEST_ASSERT_FALSE(token_matches("Bearer secret-toke", "secret-token"));
    TEST_ASSERT_FALSE(token_matches("Bearer secret-token2", "secret-token"));
    TEST_ASSERT_FALSE(token_matches("secret-token", "secret-token"));
    TEST_ASSERT_FALSE(token_matches("", "secret-token"));
    TEST_ASSERT_FALSE(token_matches("Bearer ", ""));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(test_partial_update);
    RUN_TEST(test_limits);
    RUN_TEST(test_bad_json_is_rejected);
    RUN_TEST(test_token);
    return UNITY_END();
}
