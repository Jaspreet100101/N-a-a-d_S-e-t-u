#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <numbers>

namespace naad {
inline constexpr unsigned rate = 48000;
inline constexpr unsigned speaker_channels = 2;
inline constexpr unsigned mic_channels = 1;
inline constexpr std::size_t sample_bytes = sizeof(std::int16_t);

// Signed 16-bit PCM on little-endian Arch hosts. No allocations in callbacks.
inline unsigned peak(const void* data, std::size_t bytes) noexcept {
    auto* p = static_cast<const std::byte*>(data);
    unsigned result = 0;
    for (std::size_t i = 0; i + sample_bytes <= bytes; i += sample_bytes) {
        std::int16_t s;
        std::memcpy(&s, p + i, sample_bytes);
        const int v = s;
        result = std::max(result, static_cast<unsigned>(v < 0 ? -v : v));
    }
    return result;
}

class TestMicrophone {
public:
    explicit TestMicrophone(bool enabled) : enabled_(enabled) {
        // 400 Hz, -20 dBFS; 120 samples per cycle at 48 kHz.
        for (std::size_t i = 0; i < wave_.size(); ++i)
            wave_[i] = static_cast<std::int16_t>(std::lround(3276.7 *
                std::sin(2.0 * std::numbers::pi * i / wave_.size())));
    }
    void fill(void* data, std::size_t frames) noexcept {
        if (!enabled_) {
            std::memset(data, 0, frames * sample_bytes);
            return;
        }
        auto* p = static_cast<std::byte*>(data);
        for (std::size_t i = 0; i < frames; ++i) {
            std::memcpy(p + i * sample_bytes, &wave_[position_], sample_bytes);
            if (++position_ == wave_.size()) position_ = 0;
        }
    }
private:
    bool enabled_;
    std::array<std::int16_t, rate / 400> wave_{};
    std::size_t position_ = 0;
};
}
