#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace sigproc {

// Moving on/off duty over the last half-waves: 1 s and 10 s at 50 Hz mains.
class DutyWindow {
public:
    static constexpr size_t kShort = 100;
    static constexpr size_t kLong = 1000;

    void reset();
    void push(bool on);

    // 0..1 over the window, or over what is available so far. Empty without any data.
    std::optional<float> short_duty() const;
    std::optional<float> long_duty() const;

private:
    bool get(size_t back) const;

    std::array<uint8_t, (kLong + 7) / 8> bits_{};
    size_t pos_ = 0;    // next slot
    size_t count_ = 0;  // filled slots, up to kLong
    uint32_t on_short_ = 0;
    uint32_t on_long_ = 0;
};

}  // namespace sigproc
