#pragma once

// CPU reference for the main-texture point sampler's normalized UV rules.
// The Vulkan shader implements the equivalent with fract/floor/texelFetch.
#include <algorithm>
#include <cmath>
#include <utility>

namespace milkdrop_shader {

inline int pointTexel(float uv, int size, bool wrap) {
    if (size <= 0 || !std::isfinite(uv)) return 0;
    const double coord = wrap
        ? (double(uv) - std::floor(double(uv)))
        : std::clamp(double(uv), 0.0, 1.0);
    return std::clamp(static_cast<int>(std::floor(coord * size)), 0, size - 1);
}

inline std::pair<int, int> pointTexel2D(float u, float v,
                                        int width, int height, bool wrap) {
    return {pointTexel(u, width, wrap), pointTexel(v, height, wrap)};
}

} // namespace milkdrop_shader
