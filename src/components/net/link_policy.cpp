#include "link_policy.hpp"

namespace net {

LinkPolicy::Output LinkPolicy::step(const Input &in)
{
    if (in.online) {
        online_ms_ = in.now_ms;
        access_point_ = false;
        return {};
    }
    // Once open it stays open until the connection is back.
    access_point_ |= !in.has_ssid || in.now_ms - online_ms_ >= kApAfterMs;

    Output out{.access_point = access_point_};
    const int64_t since_attempt = in.now_ms - attempt_ms_;
    if (in.busy) {
        // After new credentials an attempt with the old ones may still be running.
        if (!attempted_ || since_attempt >= kAttemptTimeoutMs) {
            out.station = Station::Disconnect;
        }
    } else if (in.has_ssid) {
        const int64_t retry = access_point_ && in.ap_in_use ? kRetryApInUseMs : kRetryMs;
        if (!attempted_ || since_attempt >= retry) {
            out.station = Station::Connect;
            attempted_ = true;
            attempt_ms_ = in.now_ms;
        }
    }
    return out;
}

}  // namespace net
