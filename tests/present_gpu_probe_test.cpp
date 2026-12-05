#include "renderer/vulkan/present_gpu_probe.h"
#include "renderer/vulkan/blur_gpu_probe.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>

int main() {
    using present_gpu_probe::PixelOrder;
    using present_gpu_probe::parseFrames;
    assert(parseFrames("10,2,3") == (std::vector<std::uint64_t>{2, 3, 10}));
    assert(parseFrames("60") == (std::vector<std::uint64_t>{60}));
    for (const auto invalid : {"", "0", "1,1", "1,", ",1", "1.0", "1000001"})
        assert(parseFrames(invalid).empty());
    // Equivalent red/green/blue/alpha texels in both Vulkan byte layouts.
    const std::array<std::uint8_t, 8> rgba = {10, 20, 30, 255, 220, 110, 40, 255};
    const std::array<std::uint8_t, 8> bgra = {30, 20, 10, 255, 40, 110, 220, 255};
    std::vector<std::uint8_t> out;
    assert(present_gpu_probe::extractRgba(rgba.data(), rgba.size(), 2, 1, PixelOrder::Rgba, out));
    assert(std::equal(out.begin(), out.end(), rgba.begin()));
    const auto before = blur_gpu_probe::summarize(out.data(), out.size(), 2, 1);
    assert(before.valid && before.mean[0] == 115.0 && before.mean[1] == 65.0 && before.mean[2] == 35.0);
    assert(present_gpu_probe::extractRgba(bgra.data(), bgra.size(), 2, 1, PixelOrder::Bgra, out));
    assert(std::equal(out.begin(), out.end(), rgba.begin()));
    assert(blur_gpu_probe::summarize(out.data(), out.size(), 2, 1).fnv1a64 == before.fnv1a64);
    assert(!present_gpu_probe::extractRgba(bgra.data(), 7, 2, 1, PixelOrder::Bgra, out));
    assert(out.empty());
    assert(!present_gpu_probe::extractRgba(nullptr, 8, 2, 1, PixelOrder::Bgra, out));
    assert(!present_gpu_probe::extractRgba(bgra.data(), bgra.size(), 0, 1, PixelOrder::Bgra, out));
    assert(!present_gpu_probe::extractRgba(bgra.data(), bgra.size(), UINT32_MAX, UINT32_MAX, PixelOrder::Bgra, out));
    std::cout << "[present-gpu-probe] swapchain channel-order and bounds PASS\n";
}
