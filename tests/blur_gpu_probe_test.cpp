#include "renderer/vulkan/blur_gpu_probe.h"
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
using namespace blur_gpu_probe;
int main() {
    const auto w = parse("warp:1");
    const auto c = parse("comp:3");
    assert(w.valid && w.stage == 0 && w.level == 0);
    assert(c.valid && c.stage == 1 && c.level == 2);
    for (const auto bad : {"", "warp:0", "warp:4", "COMp:2", "comp:1x", "comp:22", "warp:2:3"})
        assert(!parse(bad).valid);
    const std::array<std::uint8_t, 16> pixels = {
        0, 0, 0, 255,
        100, 20, 0, 255,
        200, 40, 50, 255,
        255, 60, 100, 255
    };
    const auto stats = summarize(pixels.data(), pixels.size(), 2, 2);
    assert(stats.valid && stats.pixels == 4 && stats.nonBlack == 3);
    assert(std::abs(stats.mean[0] - 138.75) < 0.00001);
    assert(std::abs(stats.mean[1] - 30.0) < 0.00001);
    assert(std::abs(stats.mean[2] - 37.5) < 0.00001);
    assert(stats.fnv1a64 != 14695981039346656037ull);
    assert(summarize(pixels.data(), pixels.size(), 2, 2).fnv1a64 == stats.fnv1a64);
    auto changed = pixels;
    changed[8] += 1;
    assert(summarize(changed.data(), changed.size(), 2, 2).fnv1a64 != stats.fnv1a64);
    assert(!summarize(pixels.data(), pixels.size() - 1, 2, 2).valid);
    assert(!summarize(nullptr, pixels.size(), 2, 2).valid);
    assert(!summarize(pixels.data(), pixels.size(), 0, 2).valid);
    std::cout << "[blur-gpu-probe] selection, bounds, RGB statistics, and hashes PASS\n";
}
