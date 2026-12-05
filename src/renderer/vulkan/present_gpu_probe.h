#pragma once
// Pure, testable conversion from 8-bit Vulkan swapchain texels to RGB order.
// This is a diagnostic of final presentation, not a reference-renderer score.
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace present_gpu_probe {
enum class PixelOrder { Rgba, Bgra };

inline std::vector<std::uint64_t> parseFrames(std::string_view text) {
    std::vector<std::uint64_t> frames;
    while (true) {
        const auto comma = text.find(',');
        const auto field = text.substr(0, comma);
        if (field.empty()) return {};
        std::uint64_t frame = 0;
        const auto* start = field.data();
        const auto* end = start + field.size();
        const auto parsed = std::from_chars(start, end, frame);
        if (parsed.ec != std::errc{} || parsed.ptr != end || frame == 0 || frame > 1000000)
            return {};
        frames.push_back(frame);
        if (comma == std::string_view::npos) break;
        text.remove_prefix(comma + 1);
    }
    std::sort(frames.begin(), frames.end());
    if (std::adjacent_find(frames.begin(), frames.end()) != frames.end()) return {};
    return frames;
}

inline bool extractRgba(const std::uint8_t* source, std::size_t byteCount,
                        std::uint32_t width, std::uint32_t height,
                        PixelOrder order, std::vector<std::uint8_t>& result) {
    result.clear();
    const std::uint64_t count = static_cast<std::uint64_t>(width) * height;
    if (!source || width == 0 || height == 0 || count > byteCount / 4u ||
        count > result.max_size() / 4u) return false;
    result.resize(static_cast<std::size_t>(count) * 4u);
    for (std::size_t i = 0; i < static_cast<std::size_t>(count); ++i) {
        const std::uint8_t* input = source + 4u * i;
        std::uint8_t* output = result.data() + 4u * i;
        output[0] = input[order == PixelOrder::Bgra ? 2 : 0];
        output[1] = input[1];
        output[2] = input[order == PixelOrder::Bgra ? 0 : 2];
        output[3] = input[3];
    }
    return true;
}
} // namespace present_gpu_probe
