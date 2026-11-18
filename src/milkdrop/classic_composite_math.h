#pragma once

#include "renderer/render_types.h"
#include "milkdrop/shader_preset_inputs.h"
#include <algorithm>
#include <cstdint>

// Classic MilkDrop 1 fixed-function composite postprocessing, after video echo
// and gamma, but before any diagnostic overlay. All operations are on already
// saturated [0,1] color channels and never modify recursive feedback textures.
namespace classic_composite {
constexpr std::uint32_t kBrighten = 1u;
constexpr std::uint32_t kDarken = 2u;
constexpr std::uint32_t kSolarize = 4u;

inline std::uint32_t flags(const PresetFeedback& f) {
    return (f.brighten ? kBrighten : 0u) |
           (f.darken ? kDarken : 0u) |
           (f.solarize ? kSolarize : 0u);
}

// The fixed-function path uses a two-triangle quad (TL, TR, BL, BR).
// Programmable hue_shader retains its independent bilinear interpolation.
inline std::array<float,3> hueTint(const milkdrop_shader::HueCorners& corners,
                                  float u, float v, float amount) {
    std::array<float,3> tint{1.f,1.f,1.f};
    if (amount <= 0.001f) return tint;
    u = std::clamp(u,0.f,1.f); v = std::clamp(v,0.f,1.f);
    amount = std::clamp(amount,0.f,1.f);
    for (unsigned c=0; c<3; ++c) {
        const float hue = u+v <= 1.f
            ? (1.f-u-v)*corners[0][c]+u*corners[1][c]+v*corners[2][c]
            : (u+v-1.f)*corners[3][c]+(1.f-v)*corners[1][c]+(1.f-u)*corners[2][c];
        tint[c] = std::lerp(1.f,hue,amount);
    }
    return tint;
}

// CPU reference for semantic tests. The GLSL composite applies this same
// sequence. The GPU effect is not certified until Vulkan output is checked.
inline float applyChannel(float channel, float gamma, std::uint32_t effects,
                          bool invert, bool hdr = false, float tint = 1.f) {
    float c = channel * std::clamp(gamma, 0.0f, 8.0f) * tint;
    if (hdr && effects == 0 && !invert) return std::max(c, 0.0f);
    c = std::clamp(c, 0.0f, 1.0f);
    if (effects & kBrighten) c = 1.0f - (1.0f - c) * (1.0f - c);
    if (effects & kDarken) c = c * c;
    if (effects & kSolarize) c = 2.0f * c * (1.0f - c);
    if (invert) c = 1.0f - c;
    return std::clamp(c, 0.0f, 1.0f);
}
} // namespace classic_composite
