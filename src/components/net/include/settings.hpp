#pragma once

#include <array>
#include <expected>
#include <string>
#include <string_view>

#include "cJSON.h"

namespace net {

// Text with a fixed maximum length, always terminated.
template <size_t kMaxLength>
class Text {
public:
    static constexpr size_t kCapacity = kMaxLength + 1;

    // False and unchanged if it is too long.
    bool assign(std::string_view s)
    {
        if (s.size() > kMaxLength) {
            return false;
        }
        chars_.fill('\0');
        s.copy(chars_.data(), s.size());
        return true;
    }

    const char *c_str() const { return chars_.data(); }
    std::string_view view() const { return chars_.data(); }
    bool empty() const { return chars_[0] == '\0'; }
    bool operator==(const Text &) const = default;

private:
    std::array<char, kCapacity> chars_{};
};

// Kept apart from config::Params, whose JSON export must not contain secrets.
struct Settings {
    Text<32> hostname;     // mDNS and DHCP name
    Text<32> ssid;         // empty = not provisioned
    Text<64> password;     // empty = open network
    Text<63> ap_password;  // of the setup access point
    Text<64> token;        // needed for every request that changes something
    Text<63> ntp_server;   // name or address, empty = no time stamps in the logs
};

// `base` with the values from `root`, an object with any of the member names above. All or
// nothing, the error is a message for the user.
std::expected<Settings, std::string> settings_from_json(const cJSON *root, const Settings &base);

// True if `authorization` is "Bearer <token>". Takes the same time wherever the first difference is.
bool token_matches(std::string_view authorization, std::string_view token);

}  // namespace net
