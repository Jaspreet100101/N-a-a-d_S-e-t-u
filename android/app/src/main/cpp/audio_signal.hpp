#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace naad {
class Tone {
    double phase_ = 0;
public:
    void reset() noexcept { phase_ = 0; }
    void render(int16_t* out, int frames, int channels, int rate) noexcept {
        const double step = 2 * std::numbers::pi * 400.0 / rate;
        for (int i = 0; i < frames; ++i) {
            const auto sample = static_cast<int16_t>(32767 * 0.08 * std::sin(phase_));
            for (int c = 0; c < channels; ++c) *out++ = sample;
            phase_ += step;
            if (phase_ >= 2 * std::numbers::pi) phase_ -= 2 * std::numbers::pi;
        }
    }
};
inline int peak(const int16_t* samples, int count) noexcept {
    int result = 0;
    for (int i = 0; i < count; ++i) {
        const int x = samples[i];
        result = std::max(result, x < 0 ? -x : x);
    }
    return result;
}
}
