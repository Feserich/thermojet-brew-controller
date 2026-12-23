#pragma once

#include <cstdint>

namespace net {

// Decides when to connect and when to open the setup access point. No ESP-IDF.
class LinkPolicy {
public:
    struct Input {
        int64_t now_ms = 0;
        bool has_ssid = false;
        bool busy = false;          // connecting, or connected without an address yet
        bool online = false;        // connected with an address
        bool ap_in_use = false;     // someone is connected to the access point
    };

    enum class Station { Keep, Connect, Disconnect };

    struct Output {
        Station station = Station::Keep;
        bool access_point = false;
    };

    static constexpr int64_t kApAfterMs = 30'000;         // offline for this long: open the AP
    static constexpr int64_t kRetryMs = 5'000;
    static constexpr int64_t kAttemptTimeoutMs = 20'000;
    static constexpr int64_t kRetryApInUseMs = 300'000;   // an attempt disturbs the AP

    Output step(const Input &in);

    // New credentials: try them at once.
    void restart() { attempted_ = false; }

private:
    bool access_point_ = false;
    bool attempted_ = false;
    int64_t attempt_ms_ = 0;
    int64_t online_ms_ = 0;  // last time online, or boot
};

}  // namespace net
