#pragma once
// Stage 13: CPU reference for the Vulkan blur_pack.comp 9-linear-tap
// binomial low-pass filter. This is not the original MilkDrop 2 blur kernel.
// The 3 positions (-1.2, 0, +1.2) in source-texel units with weights
// (5, 6, 5) exactly combine the 5-tap [1, 4, 6, 4, 1] binomial kernel
// when the input is sampled bilinearly at texel centers.
#include "milkdrop/pixel_shader_blur_math.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace milkdrop_shader::blur {
inline constexpr std::array<float, 3> kBinomialTapOffsets{-1.2f, 0.f, 1.2f};
inline constexpr std::array<float, 3> kBinomialTapWeights{5.f, 6.f, 5.f};

inline float bilinearClamped(const std::vector<float>& data, Size source,
                             float u, float v) {
    const float w = static_cast<float>(source.width);
    const float h = static_cast<float>(source.height);
    // Vulkan's CLAMP_TO_EDGE equivalent, using texel-center clamping as
    // blur_pack.comp does before the sampler lookup.
    const float x = std::clamp(u * w - 0.5f, 0.f, w - 1.f);
    const float y = std::clamp(v * h - 0.5f, 0.f, h - 1.f);
    const auto x0 = static_cast<std::uint32_t>(std::floor(x));
    const auto y0 = static_cast<std::uint32_t>(std::floor(y));
    const auto x1 = std::min(x0 + 1, source.width - 1);
    const auto y1 = std::min(y0 + 1, source.height - 1);
    const float tx = x - static_cast<float>(x0);
    const float ty = y - static_cast<float>(y0);
    auto at = [&](std::uint32_t px, std::uint32_t py) {
        return data[static_cast<std::size_t>(py) * source.width + px];
    };
    const float top = at(x0, y0) * (1.f - tx) + at(x1, y0) * tx;
    const float bottom = at(x0, y1) * (1.f - tx) + at(x1, y1) * tx;
    return top * (1.f - ty) + bottom * ty;
}

inline std::vector<float> binomialDownsample(const std::vector<float>& input,
                                             Size source, Size output) {
    if (!source.width || !source.height || !output.width || !output.height ||
        input.size() != static_cast<std::size_t>(source.width) * source.height)
        return {};
    std::vector<float> result(static_cast<std::size_t>(output.width) * output.height);
    for (std::uint32_t y = 0; y < output.height; ++y) {
        for (std::uint32_t x = 0; x < output.width; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / output.width;
            const float v = (static_cast<float>(y) + 0.5f) / output.height;
            float color = 0.f;
            for (unsigned j = 0; j != 3; ++j) {
                for (unsigned i = 0; i != 3; ++i) {
                    const float sampleU = u + kBinomialTapOffsets[i] / source.width;
                    const float sampleV = v + kBinomialTapOffsets[j] / source.height;
                    color += bilinearClamped(input, source, sampleU, sampleV) *
                             (kBinomialTapWeights[i] * kBinomialTapWeights[j] / 256.f);
                }
            }
            result[static_cast<std::size_t>(y) * output.width + x] = color;
        }
    }
    return result;
}
}  // namespace milkdrop_shader::blur
