#pragma once

namespace sigproc {

class Mean {
public:
    void add(float x)
    {
        sum_ += x;
        n_++;
    }

    // `fallback` if there was no value.
    float value_or(float fallback) const
    {
        return n_ > 0 ? sum_ / static_cast<float>(n_) : fallback;
    }

private:
    float sum_ = 0;
    int n_ = 0;
};

}  // namespace sigproc
