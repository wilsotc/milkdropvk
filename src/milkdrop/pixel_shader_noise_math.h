#pragma once
// CPU reference for the procedural 2D noise lookup used by the Stage 4 GLSL.
// This is a *stable noise texture surrogate*, not the original MilkDrop random
// seed or the original texture-generation algorithm. Every lookup wraps.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

namespace milkdrop_shader::noise {

enum class Texture { Low, LowLite, Medium, High };
enum class VolumeTexture { Low, High };
constexpr int dimension(VolumeTexture type) {
    return type == VolumeTexture::Low ? 32 : 8;
}
constexpr std::uint32_t salt(VolumeTexture type) {
    return type == VolumeTexture::Low ? 0x69c17e2bu : 0x129e5ac7u;
}

constexpr int dimension(Texture type) {
    switch (type) {
        case Texture::Low: return 256;
        case Texture::LowLite: return 32;
        case Texture::Medium: return 64;
        case Texture::High: return 32;
    }
    return 256;
}

constexpr std::uint32_t salt(Texture type) {
    switch (type) {
        case Texture::Low: return 0x3a5c7421u;
        case Texture::LowLite: return 0x1d9f02adu;
        case Texture::Medium: return 0x5b2d0c73u;
        case Texture::High: return 0x0c1e8a5bu;
    }
    return 0u;
}

constexpr std::uint32_t hash(std::uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

constexpr int wrap(int x, int size) { return (x % size + size) % size; }

inline std::array<float, 4> texel(Texture type, int x, int y) {
    const auto size = dimension(type);
    const auto sx = static_cast<std::uint32_t>(wrap(x, size));
    const auto sy = static_cast<std::uint32_t>(wrap(y, size));
    const auto base = hash((sx * 0x9e3779b9u) ^ (sy * 0x85ebca6bu) ^ salt(type));
    std::array<float, 4> out{};
    for (std::uint32_t channel = 0; channel < 4; ++channel)
        out[channel] = static_cast<float>(hash(base + (channel + 1) * 0xc2b2ae35u) & 0x00ffffffu) / 16777215.0f;
    return out;
}

inline std::array<float, 4> sample(Texture type, float u, float v) {
    const auto n = dimension(type);
    const float x = u * static_cast<float>(n) - .5f;
    const float y = v * static_cast<float>(n) - .5f;
    // Coordinates are bounded by the translator's existing finite inputs.
    const int ix = static_cast<int>(std::floor(std::remainder(x, float(n))));
    const int iy = static_cast<int>(std::floor(std::remainder(y, float(n))));
    const float tx = x - std::floor(x), ty = y - std::floor(y);
    const auto a = texel(type, ix, iy), b = texel(type, ix + 1, iy);
    const auto c = texel(type, ix, iy + 1), d = texel(type, ix + 1, iy + 1);
    std::array<float, 4> out{};
    for (int ch = 0; ch < 4; ++ch)
        out[ch] = (a[ch] * (1 - tx) + b[ch] * tx) * (1 - ty) +
                  (c[ch] * (1 - tx) + d[ch] * tx) * ty;
    return out;
}

// Deterministic 3D volume reference for the GLSL trilinear lookup.
inline std::array<float, 4> texel3D(VolumeTexture type, int x, int y, int z) {
    const int size = dimension(type);
    const auto sx = static_cast<std::uint32_t>(wrap(x, size));
    const auto sy = static_cast<std::uint32_t>(wrap(y, size));
    const auto sz = static_cast<std::uint32_t>(wrap(z, size));
    const auto base = hash((sx * 0x9e3779b9u) ^
                           (sy * 0x85ebca6bu) ^
                           (sz * 0xc2b2ae35u) ^ salt(type));
    std::array<float, 4> out{};
    for (std::uint32_t channel = 0; channel < 4; ++channel)
        out[channel] = static_cast<float>(hash(base + (channel + 1u) * 0x27d4eb2du) & 0x00ffffffu) / 16777215.0f;
    return out;
}
inline std::array<float, 4> sample3D(VolumeTexture type, float u, float v, float w) {
    const int size = dimension(type);
    const auto axis = [size](float value) {
        const float normalized = value - std::floor(value);
        const float point = normalized * float(size) - 0.5f;
        return std::pair<int, float>{int(std::floor(point)), point - std::floor(point)};
    };
    const auto [x, fx] = axis(u);
    const auto [y, fy] = axis(v);
    const auto [z, fz] = axis(w);
    std::array<float, 4> result{};
    for (int ch = 0; ch < 4; ++ch) {
        float bottom=0.f, top=0.f;
        for (int dz = 0; dz < 2; ++dz) {
            float face = 0.f;
            for (int dy = 0; dy < 2; ++dy) {
                const auto left = texel3D(type, x, y + dy, z + dz)[ch];
                const auto right = texel3D(type, x + 1, y + dy, z + dz)[ch];
                const float value = left * (1.f - fx) + right * fx;
                if (dy == 0) face = value;
                else face = face * (1.f - fy) + value * fy;
            }
            if (dz == 0) bottom = face;
            else top = face;
        }
        result[ch] = bottom * (1.f - fz) + top * fz;
    }
    return result;
}

} // namespace milkdrop_shader::noise
