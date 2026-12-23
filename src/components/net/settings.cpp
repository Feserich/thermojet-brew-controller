#include "settings.hpp"

#include <algorithm>

namespace net {

namespace {

constexpr size_t kMinSecret = 8;

bool valid_hostname(std::string_view s)
{
    return !s.empty() && s.front() != '-' && s.back() != '-' &&
           std::ranges::all_of(s, [](char c) {
               return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
           });
}

// Host name or IP address, may be empty.
bool valid_server(std::string_view s)
{
    return std::ranges::all_of(s, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '-' || c == '.' || c == ':';
    });
}

// Printable ASCII without spaces, so that it fits into an HTTP header.
bool valid_secret(std::string_view s)
{
    return s.size() >= kMinSecret &&
           std::ranges::all_of(s, [](char c) { return c > ' ' && c <= '~'; });
}

bool valid_wifi_password(std::string_view s)
{
    if (s.size() == 64) {  // raw key instead of a passphrase
        return std::ranges::all_of(s, [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        });
    }
    return s.empty() || s.size() >= kMinSecret;
}

}  // namespace

std::expected<Settings, std::string> settings_from_json(const cJSON *root, const Settings &base)
{
    if (!cJSON_IsObject(root)) {
        return std::unexpected("expected an object");
    }
    Settings s = base;
    const cJSON *item;
    cJSON_ArrayForEach(item, root) {
        const std::string_view name = item->string;
        if (!cJSON_IsString(item)) {
            return std::unexpected(std::string(name) + ": expected a string");
        }
        const std::string_view value = item->valuestring;
        bool ok;
        if (name == "hostname") {
            ok = valid_hostname(value) && s.hostname.assign(value);
        } else if (name == "ssid") {
            ok = s.ssid.assign(value);
        } else if (name == "password") {
            ok = valid_wifi_password(value) && s.password.assign(value);
        } else if (name == "ap_password") {
            ok = valid_secret(value) && s.ap_password.assign(value);
        } else if (name == "token") {
            ok = valid_secret(value) && s.token.assign(value);
        } else if (name == "ntp_server") {
            ok = valid_server(value) && s.ntp_server.assign(value);
        } else {
            return std::unexpected(std::string(name) + ": unknown setting");
        }
        if (!ok) {
            return std::unexpected(std::string(name) + ": invalid characters or length");
        }
    }
    return s;
}

bool token_matches(std::string_view authorization, std::string_view token)
{
    constexpr std::string_view kScheme = "Bearer ";
    if (token.empty() || !authorization.starts_with(kScheme)) {
        return false;
    }
    authorization.remove_prefix(kScheme.size());
    if (authorization.size() != token.size()) {
        return false;
    }
    unsigned difference = 0;
    for (size_t i = 0; i < token.size(); i++) {
        difference |= static_cast<unsigned char>(authorization[i] ^ token[i]);
    }
    return difference == 0;
}

}  // namespace net
