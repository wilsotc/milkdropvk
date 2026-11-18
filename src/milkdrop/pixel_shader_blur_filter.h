#pragma once
// CPU model of the reference-weighted two-pass RGBA8 blur.
#include "milkdrop/pixel_shader_blur_math.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace milkdrop_shader::blur {
inline constexpr std::array<float, 4> kHorizontalWeights{7.8f, 6.4f, 3.1f, 1.f};
inline constexpr std::array<float, 4> kHorizontalOffsets{2.f*3.8f/7.8f,
    2.f+2.f*2.9f/6.4f, 4.f+2.f*1.2f/3.1f, 6.6f};
inline constexpr std::array<float, 2> kVerticalWeights{14.2f, 4.1f};
inline constexpr std::array<float, 2> kVerticalOffsets{2.f*6.4f/14.2f, 2.f+2.f/4.1f};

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

inline std::vector<float> filterPass(const std::vector<float>& input,
    Size source, Size output, bool horizontal, Range previous = {}, Range current = {},
    float edgeDarken = 0.f) {
    if (!source.width || !source.height || !output.width || !output.height ||
        input.size() != static_cast<std::size_t>(source.width) * source.height)
        return {};
    std::vector<float> result(static_cast<std::size_t>(output.width) * output.height);
    for (std::uint32_t y = 0; y < output.height; ++y) {
        for (std::uint32_t x = 0; x < output.width; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / output.width;
            const float v = (static_cast<float>(y) + 0.5f) / output.height;
            const float centerU = u + 1.f/source.width;
            const float centerV = v + (horizontal ? 1.f/source.height : 0.f);
            float color = 0.f;
            for (unsigned i = 0; i < (horizontal ? 4u : 2u); ++i) {
                const auto weight = horizontal ? kHorizontalWeights[i] : kVerticalWeights[i];
                const float du = horizontal ? kHorizontalOffsets[i]/source.width : 0.f;
                const float dv = horizontal ? 0.f : kVerticalOffsets[i]/source.height;
                color += weight * (bilinearClamped(input, source, centerU+du, centerV+dv) +
                                    bilinearClamped(input, source, centerU-du, centerV-dv));
            }
            color /= 36.6f;
            result[static_cast<std::size_t>(y)*output.width+x] = horizontal
                ? normalizedByte(decodeNormalized(color, previous), current)
                : normalizedByte(color * edgeFactor(u,v,edgeDarken), {});
        }
    }
    return result;
}
inline std::vector<float> referenceBlurLevel(const std::vector<float>& input,
    Size source, Size output, bool first, Range previous = {}, Range current = {},
    float edgeDarken = 0.f) {
    const auto scratch = first ? nextSize(source) : output;
    return filterPass(filterPass(input, source, scratch, true, previous, current),
                      scratch, output, false, {}, {}, first ? edgeDarken : 0.f);
}
}  // namespace milkdrop_shader::blur
