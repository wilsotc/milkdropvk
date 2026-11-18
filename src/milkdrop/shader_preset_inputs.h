#pragma once

#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace milkdrop_shader {
// CPU-side per-preset state. A fixed seed sequence keeps deterministic captures
// repeatable while every successful load (including reload) gets new values.
// Four rows of three HLSL components, padded to std140 vec4 columns in GLSL.
using RotationRows = std::array<std::array<float,4>,4>;
struct PresetInputs {
    float time = 0.f;
    float progress = 0.f;
    std::array<float,4> random{};
    std::array<RotationRows,24> rotations{};
};
inline std::uint32_t presetHash(std::uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15;
    x *= 0x846ca68bu; return x ^ (x >> 16);
}
inline float presetRandom(std::uint32_t x) {
    return float(presetHash(x) & 0xffffffu) / 16777216.f;
}
class PresetInputClock {
public:
    void reload() { ++generation_; pending_ = true; }
    PresetInputs update(double now, std::uint64_t frame) {
        if (pending_) { start_ = now; pending_ = false; }
        PresetInputs result;
        result.time = static_cast<float>(std::fmod(std::max(0.0, now - start_), 10000.0));
        // Current port has no automatic timed playlist; progress stays frozen.
        const auto seed = presetHash(generation_ + 0x93b713u);
        for (unsigned i=0; i<4; ++i) result.random[i] = presetRandom(seed + i);
        constexpr float tau = 6.283185307179586f;
        // Guide specifies speed classes, not exact frequencies or RNG. These
        // are deterministic semantic equivalents, not original D3D samples.
        constexpr float rates[] = {0.f, 0.08f, 0.4f, 2.f, 10.f, 0.f};
        for (unsigned i=0; i<24; ++i) {
            const unsigned group = i/4;
            auto key = presetHash(seed + 0x1234u + i*31u);
            if (group == 5) key = presetHash(key ^ presetHash(static_cast<std::uint32_t>(frame)));
            const auto angle = [&](unsigned axis) {
                const float base = tau*presetRandom(key + axis);
                const float speed = rates[group]*(0.7f+0.6f*presetRandom(key+axis+3));
                return base + speed*result.time;
            };
            const float x=angle(0), y=angle(1), z=angle(2);
            const float cx=std::cos(x), sx=std::sin(x), cy=std::cos(y), sy=std::sin(y), cz=std::cos(z), sz=std::sin(z);
            // Rz*Ry*Rx in column-vector notation, transposed to HLSL rows.
            result.rotations[i] = {{{cy*cz, cy*sz, -sy, 0.f},
                {sx*sy*cz-cx*sz, sx*sy*sz+cx*cz, sx*cy, 0.f},
                {cx*sy*cz+sx*sz, cx*sy*sz-sx*cz, cx*cy, 0.f},
                {presetRandom(key+6)-0.5f, presetRandom(key+7)-0.5f, presetRandom(key+8)-0.5f, 0.f}}};
        }
        return result;
    }
private:
    std::uint32_t generation_ = 0;
    double start_ = 0.0;
    bool pending_ = true;
};
} // namespace milkdrop_shader
