#pragma once

// CPU reference for the optional HDR output transfer in hdr_present.glsl.
// Ryan Geiss's original .milk feedback continues to use [0,1] RGBA8.
// These conversions affect only final presentation, never recursive feedback.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hdr_present {

enum class Mode : std::uint8_t {
    SdrUnorm = 0,
    ScRgbLinear = 1,
    Hdr10Pq = 2,
    SdrSrgb = 3
};

using Color = std::array<float, 3>;

inline float srgbToLinear(float c) {
    c = std::max(0.0f, c);
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

inline float pqEncodeNits(float nits) {
    constexpr float m1 = 2610.0f / 16384.0f;
    constexpr float m2 = 2523.0f / 32.0f;
    constexpr float c1 = 3424.0f / 4096.0f;
    constexpr float c2 = 2413.0f / 128.0f;
    constexpr float c3 = 2392.0f / 128.0f;
    const float p = std::pow(std::clamp(nits / 10000.0f, 0.0f, 1.0f), m1);
    return std::pow((c1 + c2 * p) / (1.0f + c3 * p), m2);
}

inline Color encode(Color input, Mode mode, float paperWhiteNits = 200.0f) {
    if (mode == Mode::SdrUnorm) {
        for (float& c : input) c = std::clamp(c, 0.0f, 1.0f);
        return input;
    }
    for (float& c : input) c = srgbToLinear(c);
    if (mode == Mode::SdrSrgb) {
        for (float& c : input) c = std::clamp(c, 0.0f, 1.0f);
        return input;
    }
    paperWhiteNits = std::clamp(paperWhiteNits, 80.0f, 400.0f);
    if (mode == Mode::ScRgbLinear) {
        for (float& c : input) c *= paperWhiteNits / 80.0f;
        return input;
    }
    const Color bt2020{
        0.627404f * input[0] + 0.329283f * input[1] + 0.043313f * input[2],
        0.069097f * input[0] + 0.919540f * input[1] + 0.011362f * input[2],
        0.016391f * input[0] + 0.088013f * input[1] + 0.895595f * input[2]
    };
    return {pqEncodeNits(bt2020[0] * paperWhiteNits),
            pqEncodeNits(bt2020[1] * paperWhiteNits),
            pqEncodeNits(bt2020[2] * paperWhiteNits)};
}

} // namespace hdr_present
