#pragma once
// Pure functions for optional, fence-synchronized Vulkan RGBA8 readback.
// Compare paired presets at the SAME frame index; this is not pixel fidelity
// measurement against any other renderer.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace blur_gpu_probe {
struct Selection {
    bool valid = false;
    unsigned stage = 0; // 0 = warp, 1 = composite
    unsigned level = 0; // zero-based
};
inline Selection parse(std::string_view value) {
    if (value.size() != 6 || value[4] != ':' || value[5] < '1' || value[5] > '3')
        return {};
    if (value.substr(0, 4) == "warp")
        return {true, 0, static_cast<unsigned>(value[5] - '1')};
    if (value.substr(0, 4) == "comp")
        return {true, 1, static_cast<unsigned>(value[5] - '1')};
    return {};
}
struct Stats {
    std::array<double, 3> mean{}; // encoded 0...255 RGB, excluding alpha
    std::uint64_t fnv1a64 = 14695981039346656037ull;
    std::uint64_t pixels = 0;
    std::uint64_t nonBlack = 0;
    bool valid = false;
};
inline Stats summarize(const std::uint8_t* rgba, std::size_t byteCount,
                       std::uint32_t width, std::uint32_t height) {
    Stats output{};
    if (!rgba || width == 0 || height == 0 ||
        static_cast<std::uint64_t>(width) * height > byteCount / 4u) return output;
    output.valid = true;
    output.pixels = static_cast<std::uint64_t>(width) * height;
    for (std::uint64_t i = 0; i < output.pixels; ++i) {
        std::uint32_t luma = 0;
        for (std::size_t channel = 0; channel < 3; ++channel) {
            const std::uint8_t sample = rgba[i*4u+channel];
            output.mean[channel] += sample;
            output.fnv1a64 ^= sample;
            output.fnv1a64 *= 1099511628211ull;
            luma += sample;
        }
        if (luma != 0u) ++output.nonBlack;
    }
    for (auto& mean : output.mean) mean /= static_cast<double>(output.pixels);
    return output;
}
} // namespace blur_gpu_probe
